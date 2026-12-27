// GameSession: the conduit (ConduitBlockEntity). In water, inside a frame of prismarine, it gives conduit power to a player who is wet.
#include "falcon/game/game_session.hpp"
#include "game_session_internal.hpp"

#include "falcon/world/weather.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace falcon {

using namespace session;

// ConduitBlockEntity.updateShape: water all through the three-cube round it, then the prismarine and sea lanterns in the three rings of the
// five-cube. Sixteen of them wake it.
int GameSession::conduitFrameSize(int x, int y, int z) const {
    const Level& world = renderer_.level();
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dz = -1; dz <= 1; ++dz) {
                if (!registry_->state(world.block(x + dx, y + dy, z + dz)).has(kStateWater)) return 0;
            }
        }
    }
    int frame = 0;
    for (int dx = -2; dx <= 2; ++dx) {
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dz = -2; dz <= 2; ++dz) {
                const int ax = std::abs(dx), ay = std::abs(dy), az = std::abs(dz);
                const bool ring = (dx == 0 && (ay == 2 || az == 2)) || (dy == 0 && (ax == 2 || az == 2)) || (dz == 0 && (ax == 2 || ay == 2));
                if ((ax <= 1 && ay <= 1 && az <= 1) || !ring) continue;
                const std::string& name = registry_->type(world.block(x + dx, y + dy, z + dz)).name;
                if (name == "prismarine" || name == "prismarine_bricks" || name == "dark_prismarine" || name == "sea_lantern") ++frame;
            }
        }
    }
    return frame;
}

void GameSession::tickConduits() {
    if (remote_ || dead_ || gameTime_ % 40 != 0) return;
    constexpr int kChunks = 6;  // a whole frame reaches 96 blocks
    const bool wet = player_.inWater || rainsAt(static_cast<int>(std::floor(player_.x)), static_cast<int>(std::floor(player_.eyeY())), static_cast<int>(std::floor(player_.z)));
    const Level& world = renderer_.level();
    const int cx = chunkOf(static_cast<int>(std::floor(player_.x))), cz = chunkOf(static_cast<int>(std::floor(player_.z)));
    for (int dz = -kChunks; dz <= kChunks; ++dz) {
        for (int dx = -kChunks; dx <= kChunks; ++dx) {
            const Chunk* chunk = world.chunk({cx + dx, cz + dz});
            if (chunk == nullptr) continue;
            for (int s = 0; s < kSectionCount; ++s) {
                const SectionPtr& section = chunk->sections[static_cast<std::size_t>(s)];
                if (!section || section->isUniform()) continue;
                bool candidate = section->palette.empty();  // (a section with too many kinds for a palette is looked through)
                for (const Block entry : section->palette) candidate = candidate || registry_->type(entry).name == "conduit";
                if (!candidate) continue;
                for (int i = 0; i < kSectionVolume; ++i) {
                    if (registry_->type(section->atIndex(i)).name != "conduit") continue;
                    const int x = (cx + dx) * 16 + (i & 15), y = kMinY + s * 16 + ((i >> 8) & 15), z = (cz + dz) * 16 + ((i >> 4) & 15);
                    const int frame = conduitFrameSize(x, y, z);
                    if (frame < 16) continue;
                    const std::array<double, 3> at = {x + 0.5, y + 0.5, z + 0.5};
                    if (gameTime_ % 80 == 0) playWorldSound("block.conduit.ambient", SoundSource::Blocks, 1.0f, 1.0f, &at);
                    // ConduitBlockEntity.applyEffects: sixteen blocks of reach for every seven of the frame.
                    const double reach = frame / 7 * 16;
                    const double px = std::floor(player_.x) - x, py = std::floor(player_.y) - y, pz = std::floor(player_.z) - z;
                    if (wet && px * px + py * py + pz * pz < reach * reach) addEffect("conduit_power", 260, 0, true, true);
                }
            }
        }
    }
}

}  // namespace falcon
