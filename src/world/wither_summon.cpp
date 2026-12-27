#include "falcon/world/wither_summon.hpp"

#include "falcon/world/block_registry.hpp"

#include <string_view>

namespace falcon {

bool findWitherPattern(const Level& level, int x, int y, int z, WitherPattern& out) {
    const BlockRegistry& registry = blockRegistry();
    const auto name = [&](int bx, int by, int bz) { return std::string_view(registry.type(level.block(bx, by, bz)).name); };
    const auto skull = [&](int bx, int by, int bz) {
        const std::string_view n = name(bx, by, bz);
        return n == "wither_skeleton_skull" || n == "wither_skeleton_wall_skull";
    };
    const auto soul = [&](int bx, int by, int bz) {
        const std::string_view n = name(bx, by, bz);
        return n == "soul_sand" || n == "soul_soil";
    };
    for (int axis = 0; axis < 2; ++axis) {
        const int ax = axis == 0 ? 1 : 0, az = axis == 0 ? 0 : 1;
        for (int shift = -1; shift <= 1; ++shift) {  // (the skull just placed may be any of the three)
            const int cx = x + ax * shift, cz = z + az * shift;
            bool whole = true;
            for (int i = -1; i <= 1 && whole; ++i) whole = skull(cx + ax * i, y, cz + az * i) && soul(cx + ax * i, y - 1, cz + az * i);
            if (!whole || !soul(cx, y - 2, cz)) continue;
            if (!registry.isAir(level.block(cx - ax, y - 2, cz - az)) || !registry.isAir(level.block(cx + ax, y - 2, cz + az))) continue;
            std::size_t n = 0;
            for (int i = -1; i <= 1; ++i) {
                out.cells[n++] = {cx + ax * i, y, cz + az * i};
                out.cells[n++] = {cx + ax * i, y - 1, cz + az * i};
            }
            out.cells[n] = {cx, y - 2, cz};
            out.x = cx + 0.5;
            out.y = y - 2 + 0.05;
            out.z = cz + 0.5;
            out.yaw = axis == 0 ? 0.0f : 90.0f;
            return true;
        }
    }
    return false;
}

}  // namespace falcon
