#include "falcon/game/game_session.hpp"
#include "game_session_internal.hpp"

#include <cmath>
#include <string>

// GameSession: what the blocks the player touches do to them (Block.stepOn and Block.entityInside).

namespace falcon {

using namespace session;

void GameSession::tickContact() {
    if (remote_ || dead_ || !survivalBars()) return;  // (on a server the server does the hurting)
    const bool fireHurts = gameRuleOn("fire_damage") && !hasEffect("fire_resistance");
    // MagmaBlock.stepOn: whoever walks on it without sneaking is burnt (minecraft:hot_floor, one point).
    if (player_.onGround && !player_.sneaking && fireHurts) {
        const int x = static_cast<int>(std::floor(player_.x)), y = static_cast<int>(std::floor(player_.y - 0.2)), z = static_cast<int>(std::floor(player_.z));
        if (registry_->type(renderer_.level().block(x, y, z)).name == "magma_block") hurt(1.0f, false, false, DamageKind::Fire, "hotFloor");
    }
}

}  // namespace falcon
