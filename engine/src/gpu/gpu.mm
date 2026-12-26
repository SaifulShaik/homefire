#include "gpu/gpu.h"

#include "core/error.h"
#include "cpu/instructions.h"
#include "kernels.h"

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
  std::uint32_t first_row;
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

template <typename Number>
Memory copy_of(std::span<const Number> numbers) {
  Memory memory(std::max<std::size_t>(numbers.size_bytes(), 4));
  std::memcpy(memory.data(), numbers.data(), numbers.size_bytes());
  return memory;
}

}  // namespace

struct Memory::Buffer {
  id<MTLBuffer> metal;
};

bool is_available() { return chip().device != nil; }
std::string device_name() { return is_available() ? chip().device.name.UTF8String : ""; }

Memory::Memory(std::size_t bytes) {
  id<MTLBuffer> buffer = [chip().device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
  if (!buffer) throw Error("The graphics chip doesn't have enough memory for this. A smaller model may fit.");
  buffer_ = std::make_shared<Buffer>(buffer);
}

void* Memory::data() const { return buffer_->metal.contents; }

Matrix::Matrix(std::size_t rows, std::size_t columns)
    : rows_(rows), columns_(columns), stride_(rounded_up(columns, cpu::block_length)), memory_(rows * stride_ * sizeof(float)) {}

Matrix::Matrix(const cpu::Matrix& numbers) : Matrix(numbers.rows, numbers.columns) {
  for (std::size_t i = 0; i < rows_; ++i) std::ranges::copy(numbers.row(i), row(i).begin());
}

Weights::Weights(const cpu::Weights& weights) : rows_(weights.rows()), columns_(weights.columns()), precision_(weights.precision()) {
  if (precision_ == cpu::Precision::float32) {
    values_ = Matrix(weights.numbers()).memory();
    scales_ = Memory(4);
  } else {
    values_ = copy_of(weights.values());
    scales_ = copy_of(weights.scales());
  }
}

struct Work::State {
  id<MTLCommandBuffer> commands;
  id<MTLComputeCommandEncoder> encoder;  // does one after the other

  // `buffers` go to the places from 1 on.
  void start(std::string_view name, const Sizes& sizes, std::initializer_list<const Memory*> buffers, std::size_t width, std::size_t height = 1) {
    if (width == 0 || height == 0) return;
    id<MTLComputePipelineState> program = chip().programs.find(name)->second;
    [encoder setComputePipelineState:program];
    [encoder setBytes:&sizes length:sizeof(sizes) atIndex:0];
    NSUInteger place = 1;
    for (const Memory* memory : buffers) [encoder setBuffer:memory->buffer().metal offset:0 atIndex:place++];
    const NSUInteger group = std::min<NSUInteger>(program.maxTotalThreadsPerThreadgroup, 64);
    [encoder dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:MTLSizeMake(std::min<NSUInteger>(group, width), 1, 1)];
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
              .blocks = static_cast<std::uint32_t>(inputs.stride() / cpu::block_length), .epsilon = 0, .first_row = 0};
  // As many rows as possible in groups of 4, and the rest one by one.
  const std::size_t fours = inputs.rows() / 4;
  for (const std::size_t together : {4, 1}) {
    state_->start(std::format("multiply_{}_{}", static_cast<int>(weights.precision_), together), sizes,
                  {&weights.values_, &weights.scales_, &inputs.memory(), &outputs.memory()}, weights.rows(),
                  together == 4 ? fours : inputs.rows() % 4);
    sizes.first_row = static_cast<std::uint32_t>(fours * 4);
  }
}

void Work::rms_norm(const Matrix& inputs, const Matrix& weights, float epsilon, const Matrix& outputs) {
  const auto stride = static_cast<std::uint32_t>(inputs.stride());
  state_->start("rms_norm", {static_cast<std::uint32_t>(inputs.columns()), stride, stride, 0, epsilon, 0},
                {&inputs.memory(), &weights.memory(), &outputs.memory()}, inputs.rows());
}

void Work::multiply_by_silu(const Matrix& numbers, const Matrix& gates) {
  state_->start("multiply_by_silu", {}, {&numbers.memory(), &gates.memory()}, numbers.rows() * numbers.stride() / 4);
}

void Work::add(const Matrix& sum, const Matrix& other) {
  state_->start("add", {}, {&sum.memory(), &other.memory()}, sum.rows() * sum.stride() / 4);
}

void Work::run() {
  @autoreleasepool {
    [state_->encoder endEncoding];
    state_->encoder = nil;
    [state_->commands commit];
    [state_->commands waitUntilCompleted];
    if (state_->commands.status != MTLCommandBufferStatusCompleted) {
      throw Error(std::format("The graphics chip couldn't finish its work. {}", text_of(state_->commands.error)));
    }
  }
}

}  // namespace homefire::gpu
