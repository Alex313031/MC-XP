// What the random ticks slowly do to blocks that are not plants: copper turns green, ice melts, coral dies out of water, amethyst and dripstone grow.
// Each rule is the game's own method (26.3), named where it stands.
#include "falcon/world/block_physics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace falcon {
namespace {

// WeatheringCopper.WeatherState of a block by its name: 0 bright to 3 oxidized, -1 for one that does not weather (waxed, or not copper).
// (A copper chest is left out: its contents hang on its block here.)
int copperStage(const std::string& name) {
    if (name.starts_with("waxed_") || name.ends_with("copper_chest") || name.ends_with("golem_statue")) return -1;
    if (name.find("copper") == std::string::npos && !name.ends_with("lightning_rod")) return -1;
    if (name.starts_with("oxidized_")) return 3;
    if (name.starts_with("weathered_")) return 2;
    if (name.starts_with("exposed_")) return 1;
    return 0;
}

// A living coral of any of the five kinds: block, plant, fan or wall fan.
bool livingCoral(const std::string& name) {
    static constexpr const char* kKinds[] = {"tube_coral", "brain_coral", "bubble_coral", "fire_coral", "horn_coral"};
    return std::any_of(std::begin(kKinds), std::end(kKinds), [&](const char* kind) { return name.starts_with(kind); });
}

std::string nextCopper(const std::string& name) {
    if (name == "copper_block") return "exposed_copper";
    if (name == "exposed_copper") return "weathered_copper";
    if (name == "weathered_copper") return "oxidized_copper";
    if (name.starts_with("exposed_")) return "weathered_" + name.substr(8);
    if (name.starts_with("weathered_")) return "oxidized_" + name.substr(10);
    return "exposed_" + name;
}

}  // namespace

// ChangeOverTimeBlock.changeOverTime: now and then a stage greener, never ahead of a less weathered one within four blocks, and sooner among greener ones.
bool BlockPhysics::weatherCopper(int x, int y, int z, Block b) {
    const std::string& name = registry_.type(b).name;
    const int stage = copperStage(name);
    if (stage < 0) return false;
    if (stage == 3 || registry_.get(b, "half") == "upper" || nextFloat() >= 0.05688889f) return true;
    const auto next = registry_.find(nextCopper(name));
    if (!next) return true;  // (copper ore and raw copper have no greener kind)
    int same = 0, greener = 0;
    for (int dx = -4; dx <= 4; ++dx) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dz = -4; dz <= 4; ++dz) {
                const int far = std::abs(dx) + std::abs(dy) + std::abs(dz);
                if (far == 0 || far > 4) continue;
                const std::string& other = registry_.type(block(x + dx, y + dy, z + dz)).name;
                const int theirs = copperStage(other);
                if (theirs < 0 || (theirs < 3 && !registry_.find(nextCopper(other)))) continue;
                if (theirs < stage) return true;
                if (theirs > stage) ++greener;
                else ++same;
            }
        }
    }
    const float ratio = static_cast<float>(greener + 1) / static_cast<float>(greener + same + 1);
    if (nextFloat() >= ratio * ratio * (stage == 0 ? 0.75f : 1.0f)) return true;
    Block turned = *next;
    for (const BlockProperty& property : registry_.type(b).properties) turned = registry_.with(turned, property.name, registry_.get(b, property.name));
    if (host_.setBlock) host_.setBlock(x, y, z, turned);
    return true;
}

// IceBlock.melt: ice turns back to water.
void BlockPhysics::meltIce(int x, int y, int z) {
    if (const auto water = registry_.find("water"); water && host_.setBlock) host_.setBlock(x, y, z, *water);
}

// FrostedIceBlock.tick: the frost walker's ice cracks a stage at a time in the light, sooner where little ice is left round it, and then melts.
void BlockPhysics::frostedIceTick(int x, int y, int z, Block b) {
    static constexpr int kDir[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    int beside = 0;
    for (const auto& d : kDir) beside += registry_.state(block(x + d[0], y + d[1], z + d[2])).block == registry_.state(b).block ? 1 : 0;
    const int age = std::atoi(std::string(registry_.get(b, "age")).c_str());
    if ((nextInt(3) == 0 || beside < 4) && brightness(x, y + 1, z) > 11 - age - registry_.state(b).dampening) {
        if (age >= 3) {
            meltIce(x, y, z);
            return;
        }
        if (host_.setBlock) host_.setBlock(x, y, z, registry_.with(b, "age", std::to_string(age + 1)));  // (which schedules it again)
        return;
    }
    schedule(x, y, z, 20 + nextInt(21));
}

// CoralBlock.scanForWater for a block of it; the plants and fans hold their own water or have none.
bool BlockPhysics::wetAround(int x, int y, int z, Block b, const Reader& at) const {
    if (registry_.get(b, "waterlogged") == "true") return true;
    if (!registry_.type(b).name.ends_with("_block")) return false;
    static constexpr int kDir[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    return std::any_of(std::begin(kDir), std::end(kDir), [&](const int(&d)[3]) { return registry_.state(at(x + d[0], y + d[1], z + d[2])).has(kStateWater); });
}

void BlockPhysics::scheduleSpecial(int x, int y, int z, Block b, const Reader& at) {
    const std::string& name = registry_.type(b).name;
    if (name == "frosted_ice") schedule(x, y, z, 60 + nextInt(61));
    else if (name == "sponge") schedule(x, y, z, 1);
    else if (name == "big_dripleaf" && registry_.get(b, "tilt") != "none") schedule(x, y, z, registry_.get(b, "tilt") == "full" ? 100 : 10);
    else if (name == "composter" && registry_.get(b, "level") == "7") schedule(x, y, z, 20);
    else if (livingCoral(name) && !wetAround(x, y, z, b, at)) schedule(x, y, z, 60 + nextInt(40));
}

void BlockPhysics::specialTick(int x, int y, int z, Block b) {
    const std::string& name = registry_.type(b).name;
    if (name == "frosted_ice") {
        frostedIceTick(x, y, z, b);
        return;
    }
    if (name == "composter" && registry_.get(b, "level") == "7") {  // ComposterBlock.tick: a second after the seventh layer it is ready
        if (host_.setBlock) host_.setBlock(x, y, z, registry_.with(b, "level", "8"));
        if (host_.sound) host_.sound("block.composter.ready", 1.0f, 1.0f, x + 0.5, y + 0.5, z + 0.5);
        return;
    }
    if (name == "big_dripleaf") {  // BigDripleafBlock.tick: unstable, then half down, then all the way, then up again
        const std::string_view tilt = registry_.get(b, "tilt");
        if (tilt == "none") return;
        const char* next = tilt == "unstable" ? "partial" : tilt == "partial" ? "full" : "none";
        if (host_.setBlock) host_.setBlock(x, y, z, registry_.with(b, "tilt", next));
        if (host_.sound) host_.sound(tilt == "full" ? "block.big_dripleaf.tilt_up" : "block.big_dripleaf.tilt_down", 1.0f, 0.8f + nextFloat() * 0.4f, x + 0.5, y + 0.5, z + 0.5);
        return;
    }
    if (name == "sponge") {
        soak(x, y, z);
        return;
    }
    const Reader at = [this](int bx, int by, int bz) { return block(bx, by, bz); };
    if (!livingCoral(name) || wetAround(x, y, z, b, at)) return;
    const auto dead = registry_.find("dead_" + name);
    if (!dead || !host_.setBlock) return;
    Block out = *dead;
    for (const BlockProperty& property : registry_.type(b).properties) out = registry_.with(out, property.name, registry_.get(b, property.name));
    host_.setBlock(x, y, z, out);
}

// SpongeBlock.removeWaterBreadthFirstSearch: the water up to six blocks off through itself, 64 cells of it at most, and the sponge is wet.
void BlockPhysics::soak(int x, int y, int z) {
    const auto wet = registry_.find("wet_sponge");
    if (!wet || !host_.setBlock) return;
    static constexpr int kDir[6][3] = {{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
    std::vector<std::array<int, 4>> open{{x, y, z, 0}};
    std::set<std::array<int, 3>> seen{{x, y, z}};
    std::vector<std::array<int, 3>> soaked;
    for (std::size_t i = 0; i < open.size() && soaked.size() < 64; ++i) {
        const std::array<int, 4> from = open[i];
        for (const auto& d : kDir) {
            const std::array<int, 3> to = {from[0] + d[0], from[1] + d[1], from[2] + d[2]};
            if (soaked.size() >= 64 || !seen.insert(to).second || !registry_.state(block(to[0], to[1], to[2])).has(kStateWater)) continue;
            soaked.push_back(to);
            if (from[3] + 1 < 6) open.push_back({to[0], to[1], to[2], from[3] + 1});
        }
    }
    if (soaked.empty()) return;
    host_.setBlock(x, y, z, *wet);  // (first, so that the water it takes does not set it off again)
    for (const std::array<int, 3>& at : soaked) {
        const Block there = block(at[0], at[1], at[2]);
        // A waterlogged block dries; water, kelp and seagrass are gone.
        host_.setBlock(at[0], at[1], at[2], registry_.get(there, "waterlogged") == "true" ? registry_.with(there, "waterlogged", "false") : Block::Air);
    }
    if (host_.sound) host_.sound("block.sponge.absorb", 1.0f, 1.0f, x + 0.5, y + 0.5, z + 0.5);
}

bool BlockPhysics::playerStands(double px, double py, double pz, double fallen) {
    const int x = static_cast<int>(std::floor(px)), y = static_cast<int>(std::floor(py - 0.2)), z = static_cast<int>(std::floor(pz));
    if (!level_.isLoaded(x, z) || !host_.setBlock) return false;
    const Block b = block(x, y, z);
    const std::string& name = registry_.type(b).name;
    if (name == "farmland" && fallen > 0.5 && nextFloat() < static_cast<float>(fallen - 0.5)) {  // FarmBlock.fallOn
        if (const auto dirt = registry_.find("dirt")) return host_.setBlock(x, y, z, *dirt);
    }
    if (name == "big_dripleaf" && registry_.get(b, "tilt") == "none") host_.setBlock(x, y, z, registry_.with(b, "tilt", "unstable"));  // BigDripleafBlock.entityInside
    return false;
}

// BuddingAmethystBlock.randomTick: one time in five a side is picked, and a bud starts there or the one there grows.
void BlockPhysics::growAmethyst(int x, int y, int z) {
    static constexpr struct {
        const char* name;
        int dx, dy, dz;
    } kFaces[6] = {{"down", 0, -1, 0}, {"up", 0, 1, 0}, {"north", 0, 0, -1}, {"south", 0, 0, 1}, {"west", -1, 0, 0}, {"east", 1, 0, 0}};
    static constexpr const char* kStages[] = {"small_amethyst_bud", "medium_amethyst_bud", "large_amethyst_bud", "amethyst_cluster"};
    const auto& face = kFaces[nextInt(6)];
    const int bx = x + face.dx, by = y + face.dy, bz = z + face.dz;
    const Block there = block(bx, by, bz);
    const std::string& name = registry_.type(there).name;
    const bool water = name == "water" && registry_.state(there).fluidLevel == 0;
    std::size_t next = 0;
    if (!registry_.isAir(there) && !water) {
        while (next < 3 && (name != kStages[next] || registry_.get(there, "facing") != face.name)) ++next;
        if (next >= 3) return;
        ++next;
    }
    const auto grown = registry_.find(kStages[next]);
    if (!grown || !host_.setBlock) return;
    const bool wet = water || registry_.get(there, "waterlogged") == "true";
    host_.setBlock(bx, by, bz, registry_.with(registry_.with(*grown, "facing", face.name), "waterlogged", wet ? "true" : "false"));
}

bool BlockPhysics::ageingRandomTick(int x, int y, int z, Block b) {
    if (registry_.type(b).name == "ice") {  // IceBlock.randomTick: a lamp close by melts it
        int sky = 0, lamp = 0;
        if (host_.light) host_.light(x, y + 1, z, sky, lamp);
        if (lamp > 11 - registry_.state(b).dampening) meltIce(x, y, z);
        return true;
    }
    if (registry_.type(b).name == "budding_amethyst") {
        if (nextInt(5) == 0) growAmethyst(x, y, z);
        return true;
    }
    return weatherCopper(x, y, z, b);
}

}  // namespace falcon
