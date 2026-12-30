#include "gpu/gpu.h"

#include "core/error.h"
#include "core/pages.h"
#include "cpu/instructions.h"
#include "kernels.h"
#include "model/forward.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <map>

namespace homefire::gpu {
namespace {

// The same as in kernels.metal.
struct Sizes {
  std::uint32_t columns, stride, out_stride, blocks;
  float epsilon;
  std::uint32_t first_token, weight_rows, width, heads, key_value_heads, layer;
};

std::string text_of(NSError* error) { return error ? error.localizedDescription.UTF8String : "It gave no reason."; }

// The graphics chip, and our programs translated for it. There is one for the whole engine.
struct Chip {
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  id<MTLCommandQueue> queue = [device newCommandQueue];
  std::map<std::string, id<MTLComputePipelineState>, std::less<>> programs;

  Chip() {
    if (!device) return;
    @autoreleasepool {
      // Otherwise the translator may assume that nothing is ever "not a number", and may calculate in another order
      // from one version to the next.
      MTLCompileOptions* options = [MTLCompileOptions new];
      if (@available(macOS 15, *)) {
        options.mathMode = MTLMathModeSafe;
      } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        options.fastMathEnabled = NO;
#pragma clang diagnostic pop
      }
      NSError* error = nil;
      id<MTLLibrary> library = [device newLibraryWithSource:@(kernels) options:options error:&error];
      if (!library) throw Error(std::format("The programs for the graphics chip can't be translated. {}", text_of(error)));
      for (NSString* name in library.functionNames) {
        programs[name.UTF8String] = [device newComputePipelineStateWithFunction:[library newFunctionWithName:name] error:&error];
        if (!programs[name.UTF8String]) throw Error(std::format("The graphics chip can't run \"{}\". {}", name.UTF8String, text_of(error)));
      }
    }
  }
};

Chip& chip() {
  static Chip chip;
  return chip;
}

constexpr std::size_t rounded_up(std::size_t number, std::size_t step) { return (number + step - 1) / step * step; }

}  // namespace

struct Memory::Buffer {
  id<MTLBuffer> metal;
};

// Every chip that Apple makes for Macs has the matrix units and the memory shared with the processor.
bool is_available() {
  static const bool available = [] {
    if (@available(macOS 13, *)) return chip().device && [chip().device supportsFamily:MTLGPUFamilyApple7];
    return false;
  }();
  return available;
}
std::string device_name() { return is_available() ? chip().device.name.UTF8String : ""; }
std::uint64_t memory_limit() { return is_available() ? chip().device.recommendedMaxWorkingSetSize : 0; }
bool can_run(const ModelConfig& config) {
  return is_available() && chip().programs.contains(std::format("attend_{}", config.head_size()));
}

Memory::Memory(std::size_t bytes) {
  id<MTLBuffer> buffer = [chip().device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
  if (!buffer) throw Error("The graphics chip doesn't have enough memory for this. A smaller model may fit.");
  buffer_ = std::make_shared<Buffer>(buffer);
}

Memory Memory::around(const void* pages, std::size_t bytes) {
  id<MTLBuffer> buffer = [chip().device newBufferWithBytesNoCopy:const_cast<void*>(pages) length:rounded_up(bytes, page_size)
                                                         options:MTLResourceStorageModeShared deallocator:nil];
  if (!buffer) throw Error("The graphics chip can't use this much memory. A smaller model may fit.");
  return Memory(std::make_shared<Buffer>(buffer));
}

void* Memory::data() const { return buffer_->metal.contents; }

Matrix::Matrix(std::size_t rows, std::size_t columns)
    : rows_(rows), columns_(columns), stride_(rounded_up(columns, cpu::block_length)), memory_(rounded_up(rows, 8) * stride_ * sizeof(float)) {}

Matrix::Matrix(const cpu::Matrix& numbers) : Matrix(numbers.rows, numbers.columns) {
  for (std::size_t i = 0; i < rows_; ++i) std::ranges::copy(numbers.row(i), row(i).begin());
}

Weights::Weights(const cpu::Weights& weights) : rows_(weights.rows()), columns_(weights.columns()), precision_(weights.precision()) {
  if (precision_ == cpu::Precision::float32) {
    values_ = Matrix(weights.numbers()).memory();
    scales_ = Memory(4);
  } else {
    values_ = Memory::around(weights.values().data(), weights.values().size_bytes());
    scales_ = Memory::around(weights.scales().data(), weights.scales().size_bytes());
  }
}

Matrix Matrix::first(std::size_t rows) const {
  Matrix part = *this;
  part.rows_ = rows;
  return part;
}

cpu::Matrix Matrix::copy() const {
  cpu::Matrix result(rows_, columns_);
  for (std::size_t i = 0; i < rows_; ++i) std::ranges::copy(row(i), result.row(i).begin());
  return result;
}

Places::Places(std::span<const TextPart> parts) {
  struct Row {
    std::uint32_t first_block, position;
  };
  std::vector<Row> rows;
  std::vector<std::uint64_t> addresses;
  for (const TextPart& part : parts) {
    const std::size_t end = part.cache->length() + part.tokens.size();
    for (std::size_t i = part.cache->length(); i < end; ++i) {
      rows.push_back({static_cast<std::uint32_t>(addresses.size()), static_cast<std::uint32_t>(i)});
    }
    for (const auto& block : part.cache->blocks().first((end + cache_block - 1) / cache_block)) {
      if (!block->for_graphics_chip) {
        block->for_graphics_chip = std::make_shared<Memory>(Memory::around(block->numbers.data(), block->numbers.size() * sizeof(float)));
      }
      blocks_.push_back(*std::static_pointer_cast<Memory>(block->for_graphics_chip));
      if (@available(macOS 13, *)) addresses.push_back(blocks_.back().buffer().metal.gpuAddress);
    }
    numbers_in_layer_ = part.cache->numbers_in_layer();
  }
  rows_ = Memory(rows.size() * sizeof(Row));
  std::memcpy(rows_.data(), rows.data(), rows.size() * sizeof(Row));
  addresses_ = Memory(addresses.size() * sizeof(std::uint64_t));
  std::memcpy(addresses_.data(), addresses.data(), addresses.size() * sizeof(std::uint64_t));
}

struct Work::State {
  id<MTLCommandBuffer> commands;
  id<MTLComputeCommandEncoder> encoder;  // does one after the other

  // `buffers` go to the places from 1 on.
  id<MTLComputePipelineState> prepare(std::string_view name, const Sizes& sizes, std::initializer_list<const Memory*> buffers) {
    id<MTLComputePipelineState> program = chip().programs.find(name)->second;
    [encoder setComputePipelineState:program];
    [encoder setBytes:&sizes length:sizeof(sizes) atIndex:0];
    NSUInteger place = 1;
    for (const Memory* memory : buffers) [encoder setBuffer:memory->buffer().metal offset:0 atIndex:place++];
    return program;
  }

  void start(std::string_view name, const Sizes& sizes, std::initializer_list<const Memory*> buffers, std::size_t threads, std::size_t rows = 1) {
    if (threads == 0 || rows == 0) return;
    const NSUInteger most = std::min<NSUInteger>(prepare(name, sizes, buffers).maxTotalThreadsPerThreadgroup, 64);
    [encoder dispatchThreads:MTLSizeMake(threads, rows, 1) threadsPerThreadgroup:MTLSizeMake(std::min<NSUInteger>(most, threads), 1, 1)];
  }

  // For programs whose threads work together, 32 in each group.
  void start_groups(std::string_view name, const Sizes& sizes, std::initializer_list<const Memory*> buffers, std::size_t width, std::size_t height) {
    if (width == 0 || height == 0) return;
    prepare(name, sizes, buffers);
    [encoder setThreadgroupMemoryLength:8 * cpu::block_length * sizeof(float) atIndex:0];
    [encoder dispatchThreadgroups:MTLSizeMake(width, height, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
  }
};

Work::Work() : state_(std::make_unique<State>()) {
  @autoreleasepool {
    state_->commands = [chip().queue commandBuffer];
    state_->encoder = [state_->commands computeCommandEncoder];
  }
}

Work::~Work() {
  if (state_->encoder) [state_->encoder endEncoding];  // Metal insists on this, even if it never ran
}

void Work::multiply(const Weights& weights, const Matrix& inputs, const Matrix& outputs) {
  Sizes sizes{.columns = static_cast<std::uint32_t>(inputs.columns()), .stride = static_cast<std::uint32_t>(inputs.stride()),
              .out_stride = static_cast<std::uint32_t>(outputs.stride()),
              .blocks = static_cast<std::uint32_t>(inputs.stride() / cpu::block_length), .epsilon = 0,
              .first_token = 0, .weight_rows = static_cast<std::uint32_t>(weights.rows()), .width = 0, .heads = 0, .key_value_heads = 0, .layer = 0};
  const std::initializer_list<const Memory*> buffers = {&weights.values_, &weights.scales_, &inputs.memory(), &outputs.memory()};
  const std::string name = std::format("multiply_{}_", static_cast<int>(weights.precision_));
  if (inputs.rows() == 1) return state_->start_groups(name + "one", sizes, buffers, (weights.rows() + 3) / 4, 1);
  // As many tokens as possible in groups of 32, and the rest in groups of 8. Tables have room for whole groups.
  const std::size_t whole = inputs.rows() / 32, rows = (weights.rows() + 7) / 8;
  state_->start_groups(name + "32", sizes, buffers, rows, whole);
  sizes.first_token = static_cast<std::uint32_t>(whole * 32);
  state_->start_groups(name + "8", sizes, buffers, rows, (inputs.rows() % 32 + 7) / 8);
}

void Work::rms_norm(const Matrix& inputs, const Matrix& weights, float epsilon, const Matrix& outputs) {
  const auto stride = static_cast<std::uint32_t>(inputs.stride());
  state_->start("rms_norm", {static_cast<std::uint32_t>(inputs.columns()), stride, stride, 0, epsilon, 0, 0, 0, 0, 0, 0},
                {&inputs.memory(), &weights.memory(), &outputs.memory()}, inputs.rows());
}

void Work::multiply_by_silu(const Matrix& numbers, const Matrix& gates) {
  state_->start("multiply_by_silu", {}, {&numbers.memory(), &gates.memory()}, numbers.rows() * numbers.stride() / 4);
}

void Work::add(const Matrix& sum, const Matrix& other) {
  state_->start("add", {}, {&sum.memory(), &other.memory()}, sum.rows() * sum.stride() / 4);
}

void Work::rotate(const Matrix& numbers, const Matrix& cosines, const Matrix& sines) {
  Sizes sizes{};
  sizes.stride = static_cast<std::uint32_t>(numbers.stride());
  sizes.out_stride = static_cast<std::uint32_t>(cosines.stride());
  sizes.width = static_cast<std::uint32_t>(cosines.columns() * 2);
  state_->start("rotate", sizes, {&numbers.memory(), &cosines.memory(), &sines.memory()}, numbers.columns() / 8, numbers.rows());
}

void Work::remember(const Matrix& keys, const Matrix& values, const Places& places, std::size_t layer) {
  Sizes sizes{};
  sizes.stride = static_cast<std::uint32_t>(keys.stride());
  sizes.width = static_cast<std::uint32_t>(keys.columns());
  sizes.layer = static_cast<std::uint32_t>(layer * places.numbers_in_layer_);
  // The program finds the blocks by their addresses. Metal has to be told that they are in use.
  for (const Memory& block : places.blocks_) [state_->encoder useResource:block.buffer().metal usage:MTLResourceUsageRead | MTLResourceUsageWrite];
  state_->start("remember", sizes, {&keys.memory(), &values.memory(), &places.rows_, &places.addresses_}, keys.columns() / 4, keys.rows());
}

void Work::attend(const Matrix& queries, const Places& places, std::size_t layer, HeadCounts heads, const Matrix& mixed) {
  Sizes sizes{};
  sizes.stride = static_cast<std::uint32_t>(queries.stride());
  sizes.width = heads.key_value_heads * heads.size;
  sizes.heads = heads.heads;
  sizes.key_value_heads = heads.key_value_heads;
  sizes.layer = static_cast<std::uint32_t>(layer * places.numbers_in_layer_);
  state_->start_groups(std::format("attend_{}", heads.size), sizes, {&queries.memory(), &places.rows_, &places.addresses_, &mixed.memory()},
                       heads.heads, queries.rows());
}

void Work::run() {
  @autoreleasepool {
    [state_->encoder endEncoding];
    state_->encoder = nil;
    [state_->commands commit];
    [state_->commands waitUntilCompleted];
    if (state_->commands.status != MTLCommandBufferStatusCompleted) {
      if (state_->commands.error.code == MTLCommandBufferErrorOutOfMemory) {
        throw Error("The graphics chip ran out of memory. Try a smaller model, or close other programs.");
      }
      throw Error(std::format("The graphics chip couldn't finish its work. {}", text_of(state_->commands.error)));
    }
  }
}

}  // namespace homefire::gpu
