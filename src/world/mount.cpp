#include "falcon/world/mount.hpp"

#include "falcon/world/mob.hpp"

#include <algorithm>
#include <cmath>

namespace falcon {
namespace {

constexpr double kMinHealth = 15.0, kMaxHealth = 30.0;  // generateMaxHealth: 15 + [0,8) + [0,9)
constexpr double kMinSpeed = 0.1125, kMaxSpeed = 0.3375;  // generateSpeed: (0.45 + 3 x [0,0.3)) x 0.25
constexpr double kMinJump = 0.4, kMaxJump = 1.0;          // generateJumpStrength: 0.4 + 3 x [0,0.2)
constexpr float kChestedSpeed = 0.175f, kChestedJump = 0.5f;  // AbstractChestedHorse.createBaseChestedHorseAttributes

}  // namespace

bool isHorseKind(std::string_view species) { return species == "horse" || species == "donkey" || species == "mule" || species == "llama"; }

void rollMountAttributes(Mob& m, const std::function<float()>& random) {
    if (m.species == nullptr || !isHorseKind(m.species->id)) return;
    const auto below = [&](int bound) { return static_cast<float>(std::min(bound - 1, static_cast<int>(random() * static_cast<float>(bound)))); };
    const float first = below(8), second = below(9);
    m.baseHealth = 15.0f + first + second;
    m.health = m.baseHealth;
    if (std::string_view(m.species->id) != "horse") {
        m.baseSpeed = kChestedSpeed;
        m.mount.jumpStrength = kChestedJump;
        return;
    }
    const float a = random(), b = random(), c = random();
    m.baseSpeed = (0.45f + 0.3f * (a + b + c)) * 0.25f;
    const float d = random(), e = random(), f = random();
    m.mount.jumpStrength = 0.4f + 0.2f * (d + e + f);
}

double foalAttribute(double first, double second, double min, double max, float a, float b, float c) {
    first = std::clamp(first, min, max);
    second = std::clamp(second, min, max);
    const double margin = 0.15 * (max - min);
    const double span = std::abs(first - second) + margin * 2.0;
    const double mean = (first + second) / 2.0;
    const double draw = (static_cast<double>(a) + static_cast<double>(b) + static_cast<double>(c)) / 3.0 - 0.5;
    const double value = mean + span * draw;
    if (value > max) return max - (value - max);
    if (value < min) return min + (min - value);
    return value;
}

void inheritMountAttributes(Mob& baby, const Mob& first, const Mob& second, const std::function<float()>& random) {
    const auto mix = [&](double a, double b, double min, double max) {
        const float x = random(), y = random(), z = random();
        return static_cast<float>(foalAttribute(a, b, min, max, x, y, z));
    };
    baby.baseHealth = mix(first.healthValue(), second.healthValue(), kMinHealth, kMaxHealth);
    baby.baseSpeed = mix(first.baseSpeed, second.baseSpeed, kMinSpeed, kMaxSpeed);
    baby.mount.jumpStrength = mix(first.mount.jumpStrength, second.mount.jumpStrength, kMinJump, kMaxJump);
    baby.health = baby.healthValue();
}

}  // namespace falcon
