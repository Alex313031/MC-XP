#pragma once

// The animals a player can sit on (AbstractHorse and its kin): what one of them is born with, what it remembers, and what it does under a rider.
// The state lives in Mob::mount; the rules are here so that they can be read and tested without a world.

#include <functional>
#include <string_view>

namespace falcon {

struct Mob;

struct MountState {
    float jumpStrength = 0.0f;  // the jump_strength attribute; 0 for an animal that has none
    int temper = 0;             // AbstractHorse.temper: how close an untamed one is to giving in, 0..mountMaxTemper
    bool ridden = false;        // the player is on its back (not saved: the game puts its rider down on leaving)
};

// AbstractHorse's own: horses, donkeys, mules and llamas.
[[nodiscard]] bool isHorseKind(std::string_view species);

// What one item does for a horse (AbstractHorse.handleEating) or a llama (Llama.handleEating): the health it heals, the seconds of growing up it
// saves a foal, the temper it adds, and whether a grown tamed one falls in love on it. All zero for something it does not eat.
struct MountFood {
    float heal = 0.0f;
    int growSeconds = 0;
    int temper = 0;
    bool love = false;
    [[nodiscard]] bool edible() const { return heal > 0.0f || growSeconds > 0 || temper > 0 || love; }
};
[[nodiscard]] MountFood mountFood(std::string_view species, std::string_view item);
// AbstractHorse.getMaxTemper and Llama's.
[[nodiscard]] constexpr int mountMaxTemper(bool llama) { return llama ? 30 : 100; }
// Horse.canMate, Donkey.canMate and Llama.canMate: horses and donkeys with each other, llamas with llamas, a mule with nobody.
[[nodiscard]] bool mountSpeciesMate(std::string_view first, std::string_view second);
// AbstractHorse.canParent: tamed, grown, unhurt and with nobody on its back.
[[nodiscard]] bool mountCanParent(const Mob& m);

// AbstractHorse.generateMaxHealth, generateSpeed and generateJumpStrength, and Horse.randomizeAttributes / AbstractChestedHorse's: a horse rolls all
// three, a donkey, a mule or a llama its health only. `random` gives 0..1. Fills the mob's base health, speed and jump strength.
void rollMountAttributes(Mob& m, const std::function<float()>& random);

// AbstractHorse.createOffspringAttribute: a foal's value from its parents', inside the range the attribute is rolled in; `a`, `b` and `c` are draws of 0..1.
[[nodiscard]] double foalAttribute(double first, double second, double min, double max, float a, float b, float c);
// AbstractHorse.setOffspringAttributes: health, speed and jump strength of the baby of these two.
void inheritMountAttributes(Mob& baby, const Mob& first, const Mob& second, const std::function<float()>& random);

}  // namespace falcon
