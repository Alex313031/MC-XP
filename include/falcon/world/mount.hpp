#pragma once

// The animals a player can sit on (AbstractHorse and its kin): what one of them is born with, what it remembers, and what it does under a rider.
// The state lives in Mob::mount; the rules are here so that they can be read and tested without a world.

#include <functional>
#include <string_view>

namespace falcon {

struct Mob;

struct MountState {
    float jumpStrength = 0.0f;  // the jump_strength attribute; 0 for an animal that has none
};

// AbstractHorse's own: horses, donkeys, mules and llamas.
[[nodiscard]] bool isHorseKind(std::string_view species);

// AbstractHorse.generateMaxHealth, generateSpeed and generateJumpStrength, and Horse.randomizeAttributes / AbstractChestedHorse's: a horse rolls all
// three, a donkey, a mule or a llama its health only. `random` gives 0..1. Fills the mob's base health, speed and jump strength.
void rollMountAttributes(Mob& m, const std::function<float()>& random);

// AbstractHorse.createOffspringAttribute: a foal's value from its parents', inside the range the attribute is rolled in; `a`, `b` and `c` are draws of 0..1.
[[nodiscard]] double foalAttribute(double first, double second, double min, double max, float a, float b, float c);
// AbstractHorse.setOffspringAttributes: health, speed and jump strength of the baby of these two.
void inheritMountAttributes(Mob& baby, const Mob& first, const Mob& second, const std::function<float()>& random);

}  // namespace falcon
