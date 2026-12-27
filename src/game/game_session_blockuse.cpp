// What a right click does beyond a tool on a block: things put on water, and the blocks with rules of their own (26.3).

#include "falcon/game/game_session.hpp"

#include <array>
#include <cmath>
#include <string>

namespace falcon {

// PlaceOnWaterBlockItem.use (lily pads, frogspawn): the aim stops at the first water source, which a block ray looks straight through,
// and the item goes down on top of it.
bool GameSession::placeOnWater(ItemStack& stack, const std::array<double, 3>& eye, const std::array<double, 3>& look, bool offhand) {
    const std::string& name = stack.type().name;
    if (name != "lily_pad" && name != "frogspawn") return false;
    const double reach = target_ ? target_->distance : 4.5;
    for (double distance = 0.0; distance <= reach; distance += 0.05) {
        const int x = static_cast<int>(std::floor(eye[0] + look[0] * distance));
        const int y = static_cast<int>(std::floor(eye[1] + look[1] * distance));
        const int z = static_cast<int>(std::floor(eye[2] + look[2] * distance));
        const Block there = renderer_.level().block(x, y, z);
        if (registry_->type(there).name != "water" || registry_->state(there).fluidLevel != 0) continue;
        const auto block = registry_->find(name);
        if (!block || !registry_->isAir(renderer_.level().block(x, y + 1, z))) return false;
        setBlock(x, y + 1, z, *block);
        const std::array<double, 3> where = {x + 0.5, y + 1.0, z + 0.5};
        playWorldSound(name == "lily_pad" ? "block.lily_pad.place" : "block.frogspawn.place", SoundSource::Blocks, 1.0f, 1.0f, &where);
        swingArm(offhand);
        useUpOne(stack);
        return true;
    }
    return false;
}

}  // namespace falcon
