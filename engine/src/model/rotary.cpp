#include "model/rotary.h"

#include <cmath>

namespace homefire {

Rotation::Rotation(const ModelConfig& config, std::size_t first_position, std::size_t count)
    : cosines(count, static_cast<std::size_t>(config.head_size() / 2)), sines(count, cosines.columns) {
  for (std::size_t pair = 0; pair < cosines.columns; ++pair) {
    // The first pair turns by one radian per position, and each later one more slowly. This is worked out
    // in float32, because the library does so too and the angles should round the same way.
    const float exponent = static_cast<float>(2 * pair) / static_cast<float>(config.head_size());
    const float speed = 1.0f / std::pow(static_cast<float>(config.rope_theta), exponent);
    for (std::size_t row = 0; row < count; ++row) {
      const float angle = static_cast<float>(first_position + row) * speed;
      cosines.row(row)[pair] = std::cos(angle);
      sines.row(row)[pair] = std::sin(angle);
    }
  }
}

void Rotation::apply(std::size_t row, std::span<float> vector) const {
  const auto cosine = cosines.row(row);
  const auto sine = sines.row(row);
  const auto first = vector.first(cosine.size());
  const auto second = vector.subspan(cosine.size());
  for (std::size_t i = 0; i < cosine.size(); ++i) {
    const float a = first[i];
    const float b = second[i];
    first[i] = a * cosine[i] - b * sine[i];
    second[i] = b * cosine[i] + a * sine[i];
  }
}

}  // namespace homefire
