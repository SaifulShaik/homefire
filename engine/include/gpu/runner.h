#pragma once

#include "cpu/math.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace homefire {
struct Model;
struct ModelConfig;
struct Rotation;
struct TextPart;
}  // namespace homefire

namespace homefire::gpu {

// Where models run. `automatic` takes the graphics chip if there is one that can do it.
enum class Choice { automatic, processor, graphics };
Choice usual_choice();
void set_usual_choice(Choice choice);

// Whether this computer has a graphics chip that the engine can use: one made by Apple.
bool is_available();
std::string device_name();
std::uint64_t memory_limit();  // how many bytes it may use before it gets slow
bool can_run(const ModelConfig& config);

// Runs a model on the graphics chip. It uses the model's own weights, so these have to stay where they are.
class Runner {
 public:
  virtual ~Runner() = default;

  // The same as `forward` and `score` in model/forward.h, which call these. It starts with the embeddings.
  virtual cpu::Matrix run(const cpu::Matrix& embeddings, std::span<const TextPart> parts, std::span<const Rotation> rotations) = 0;
  virtual cpu::Matrix score(const cpu::Matrix& rows) = 0;
};

// Throws Error if the graphics chip can't do it.
std::shared_ptr<Runner> make_runner(const Model& model);

}  // namespace homefire::gpu
