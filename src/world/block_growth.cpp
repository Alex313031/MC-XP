// Bone meal on what is not a crop or a sapling: the grass it spreads over a lawn, the moss it spreads over stone, and the plants that answer it in
// their own way. Each is the game's own performBonemeal (26.3), named where it stands.
#include "falcon/world/block_physics.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace falcon {
namespace {

// #moss_replaceable: the stones and soils of the overworld, and the cave vines.
bool mossReplaces(const std::string& name) {
    static constexpr const char* kNames[] = {"stone", "granite", "diorite", "andesite", "tuff", "deepslate", "dirt", "grass_block", "podzol", "coarse_dirt", "mycelium",
                                             "rooted_dirt", "moss_block", "pale_moss_block", "mud", "muddy_mangrove_roots", "cave_vines", "cave_vines_plant"};
    return std::any_of(std::begin(kNames), std::end(kNames), [&](const char* n) { return name == n; });
}

}  // namespace

// A plant of two halves where there is room for it (DoublePlantBlock.placeAt).
bool BlockPhysics::placeDouble(int x, int y, int z, const char* name) {
    const auto plant = registry_.find(name);
    if (!plant || !host_.setBlock || !registry_.isAir(block(x, y + 1, z))) return false;
    // The upper half goes first, so that the neighbour update of the lower one finds its partner.
    host_.setBlock(x, y + 1, z, registry_.with(*plant, "half", "upper"));
    host_.setBlock(x, y, z, registry_.with(*plant, "half", "lower"));
    return true;
}

// GrassBlock.performBonemeal: 128 short walks from the grass, each planting a tuft or a flower on the grass it ends on.
void BlockPhysics::boneMealGrass(int x, int y, int z) {
    const auto grass = registry_.find("short_grass"), dandelion = registry_.find("dandelion"), poppy = registry_.find("poppy");
    if (!host_.setBlock || !grass || !dandelion || !poppy) return;
    const int self = registry_.state(block(x, y, z)).block;
    for (int i = 0; i < 128; ++i) {
        int px = x, py = y + 1, pz = z;
        bool on = true;
        for (int j = 0; on && j < i / 16; ++j) {
            px += nextInt(3) - 1;
            py += (nextInt(3) - 1) * nextInt(3) / 2;
            pz += nextInt(3) - 1;
            on = registry_.state(block(px, py - 1, pz)).block == self && !registry_.state(block(px, py, pz)).has(kStateFullCollision);
        }
        if (!on) continue;
        const Block there = block(px, py, pz);
        if (registry_.type(there).name == "short_grass") {
            if (nextInt(10) == 0) placeDouble(px, py, pz, "tall_grass");
        } else if (registry_.isAir(there) && registry_.state(block(px, py - 1, pz)).block == self) {
            host_.setBlock(px, py, pz, nextInt(8) == 0 ? (nextInt(3) == 0 ? *poppy : *dandelion) : *grass);
        }
    }
}

// MossBlock.performBonemeal (the moss_patch_bonemeal feature, a VegetationPatchFeature): a patch of moss two or three blocks out over the stone and
// soil round it, with carpet, grass and azaleas on top.
void BlockPhysics::boneMealMoss(int x, int y, int z) {
    if (!host_.setBlock) return;
    const int self = registry_.state(block(x, y, z)).block;
    const bool pale = registry_.type(self).name == "pale_moss_block";
    const int rx = 2 + nextInt(2), rz = 2 + nextInt(2);
    for (int dx = -rx; dx <= rx; ++dx) {
        for (int dz = -rz; dz <= rz; ++dz) {
            const bool edgeX = std::abs(dx) == rx, edgeZ = std::abs(dz) == rz;
            if (edgeX && edgeZ) continue;
            if ((edgeX || edgeZ) && nextFloat() > 0.75f) continue;
            int py = y + 1;
            for (int k = 0; k < 5 && registry_.isAir(block(x + dx, py, z + dz)); ++k) --py;
            for (int k = 0; k < 5 && !registry_.isAir(block(x + dx, py, z + dz)); ++k) ++py;
            const Block ground = block(x + dx, py - 1, z + dz);
            if (!registry_.isAir(block(x + dx, py, z + dz)) || !mossReplaces(registry_.type(ground).name)) continue;
            host_.setBlock(x + dx, py - 1, z + dz, registry_.defaultState(self));
            if (nextFloat() >= 0.6f) continue;
            const char* plant = nullptr;
            if (pale) {
                plant = nextInt(3) == 0 ? "short_grass" : "pale_moss_carpet";
            } else {
                const int roll = nextInt(96);  // moss_vegetation: azaleas 4 and 7, carpet 25, grass 50, tall grass 10
                plant = roll < 4 ? "flowering_azalea" : roll < 11 ? "azalea" : roll < 36 ? "moss_carpet" : roll < 86 ? "short_grass" : "tall_grass";
            }
            if (std::string_view(plant) == "tall_grass") placeDouble(x + dx, py, z + dz, plant);
            else if (const auto put = registry_.find(plant)) host_.setBlock(x + dx, py, z + dz, *put);
        }
    }
}

bool BlockPhysics::canBoneMealOther(int x, int y, int z) const {
    const Block b = block(x, y, z);
    const std::string& name = registry_.type(b).name;
    const bool clear = registry_.isAir(block(x, y + 1, z));
    if (name == "grass_block" || name == "moss_block" || name == "pale_moss_block") return clear;
    return false;
}

bool BlockPhysics::boneMealOther(int x, int y, int z) {
    const Block b = block(x, y, z);
    const std::string& name = registry_.type(b).name;
    if (name == "grass_block") {
        boneMealGrass(x, y, z);
        return true;
    }
    if (name == "moss_block" || name == "pale_moss_block") {
        boneMealMoss(x, y, z);
        return true;
    }
    return false;
}

}  // namespace falcon
