#pragma once

#include "falcon/world/chunk.hpp"

#include <array>

namespace falcon {

// WitherSkullBlock.checkSpawn: three wither skeleton skulls on a T of soul sand or soul soil, with air either side of its foot.
struct WitherPattern {
    std::array<std::array<int, 3>, 7> cells{};  // the blocks the wither is made of
    double x = 0.0, y = 0.0, z = 0.0;           // where it rises
    float yaw = 0.0f;
};

// Whether the skull just put at (x, y, z) completes the pattern.
[[nodiscard]] bool findWitherPattern(const Level& level, int x, int y, int z, WitherPattern& out);

}  // namespace falcon
