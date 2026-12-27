// The wits of the species that do not fit the shared ones (walk, strike, shoot): each is a short form of the game's goals for it.
#include "mob_brain.hpp"

#include "falcon/world/block_registry.hpp"

#include <cmath>
#include <string_view>

namespace falcon {
namespace {

constexpr float kDegrees = 57.29577951308232f;

float yawTowards(double dx, double dz) { return static_cast<float>(std::atan2(-dx, dz)) * kDegrees; }

// AbstractCubeMob's move control: it sits, then hops towards the player (or anywhere), more often when it hunts; a touch is its attack.
void cube(MobActs& a) {
    Mob& m = a.m;
    const bool magma = std::string_view(m.species->id) == "magma_cube";
    const double range = static_cast<double>(m.species->follow);
    const bool hunting = a.in.playerTargetable && a.in.difficulty > 0 && a.distSq < range * range && a.canSeePlayer();
    m.target = hunting ? 1 : 0;
    if (m.attackCooldown > 0) --m.attackCooldown;
    if (hunting) {
        a.turnBody(yawTowards(a.dx, a.dz), 10.0f);
        a.lookAt(a.in.player[0], a.in.playerEyeY, a.in.player[2]);
    } else {
        a.lookAhead();
    }
    if (m.onGround) {
        if (--m.repathTimer <= 0) {
            m.repathTimer = (a.randomInt(20) + 10) * (magma ? 4 : 1) / (hunting ? 3 : 1);
            if (!hunting && a.randomInt(3) == 0) m.yaw = a.random() * 360.0f - 180.0f;
            const double yaw = static_cast<double>(m.yaw / kDegrees);
            const double push = 0.2 + 0.05 * static_cast<double>(m.size);
            m.vx = -std::sin(yaw) * push;
            m.vz = std::cos(yaw) * push;
            m.vy = 0.42 + (magma ? 0.1 * static_cast<double>(m.size) : 0.0);
            a.sound(m.size > 1 ? (magma ? "entity.magma_cube.jump" : "entity.slime.jump") : (magma ? "entity.magma_cube.squish_small" : "entity.slime.jump_small"),
                    0.4f * static_cast<float>(m.size), (a.random() - a.random()) * 0.2f + 1.0f);
        }
    } else {
        m.moveSpeed = 1.0f;
    }
    // Slime.isDealsDamage: the smallest slime is harmless, the smallest magma cube is not.
    const double reach = static_cast<double>(m.width) * 0.6 + 0.3;
    if (hunting && (magma || m.size > 1) && m.attackCooldown <= 0 && a.dx * a.dx + a.dz * a.dz < reach * reach && std::abs(a.dy) < static_cast<double>(m.height)) {
        m.attackCooldown = 20;
        a.hurtPlayer(static_cast<float>(magma ? m.size + 2 : m.size), 0.4f);
        a.sound("entity.slime.attack", 1.0f, 1.0f);
    }
}

// How fast a swimmer goes, in blocks a tick.
double swimSpeed(std::string_view id) {
    if (id == "dolphin") return 0.3;
    if (id == "tadpole") return 0.06;
    return 0.1;
}

// Water at a cell and in the one above it, so that a swimmer does not head for the air.
bool wet(const Level& level, int x, int y, int z) {
    return level.isLoaded(x, z) && blockRegistry().state(level.block(x, y, z)).has(kStateWater);
}

// Steers towards a point in the water (the velocity is pulled a tenth of the way there each tick).
void swimTo(MobActs& a, double tx, double ty, double tz, double speed) {
    Mob& m = a.m;
    const double x = tx - m.x, y = ty - m.y, z = tz - m.z;
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length < 0.3) return;
    m.vx += (x / length * speed - m.vx) * 0.1;
    m.vy += (y / length * speed - m.vy) * 0.1;
    m.vz += (z / length * speed - m.vz) * 0.1;
    a.turnBody(yawTowards(x, z), 10.0f);
}

// RandomSwimmingGoal: a new place in the water round it now and then, or straight away from the player when it was hit (PanicGoal).
void swimAround(MobActs& a, double speed) {
    Mob& m = a.m;
    a.lookAhead();
    if (m.panic > 0) {
        --m.panic;
        speed *= 2.0;
        m.flyTargetX = m.x - a.dx;
        m.flyTargetY = m.y - a.dy * 0.3;
        m.flyTargetZ = m.z - a.dz;
    } else if (--m.flyTimer <= 0) {
        m.flyTimer = 40 + a.randomInt(80);
        for (int tries = 0; tries < 8; ++tries) {
            const double x = m.x + a.randomInt(17) - 8, y = m.y + a.randomInt(7) - 3, z = m.z + a.randomInt(17) - 8;
            const int bx = static_cast<int>(std::floor(x)), by = static_cast<int>(std::floor(y)), bz = static_cast<int>(std::floor(z));
            if (!wet(a.level, bx, by, bz) || !wet(a.level, bx, by + 1, bz)) continue;
            m.flyTargetX = x;
            m.flyTargetY = y;
            m.flyTargetZ = z;
            break;
        }
    }
    if (m.flyTargetX != 0.0 || m.flyTargetZ != 0.0) swimTo(a, m.flyTargetX, m.flyTargetY, m.flyTargetZ, speed);
}

// Out of the water: a fish throws itself about (AbstractFish.aiStep), the rest lie where they are.
void beached(MobActs& a) {
    Mob& m = a.m;
    a.lookAhead();
    const std::string_view id = m.species->id;
    if (m.onGround && (id == "cod" || id == "salmon" || id == "pufferfish" || id == "tropical_fish" || id == "tadpole")) {
        m.vx = static_cast<double>(a.random() - 0.5f) * 0.1;
        m.vy = 0.4;
        m.vz = static_cast<double>(a.random() - 0.5f) * 0.1;
        a.sound(id == "tadpole" ? "entity.tadpole.flop" : "entity.cod.flop", 1.0f, 1.0f);
    }
}

bool playerInWater(const MobActs& a) {
    return wet(a.level, static_cast<int>(std::floor(a.in.player[0])), static_cast<int>(std::floor(a.in.player[1] + 0.4)), static_cast<int>(std::floor(a.in.player[2])));
}

// Dolphin: rams back at whoever hit it, keeps a swimmer company and gives them Dolphin's Grace (DolphinSwimWithPlayerGoal), and leaps (DolphinJumpGoal).
void dolphin(MobActs& a) {
    Mob& m = a.m;
    if (m.attackCooldown > 0) --m.attackCooldown;
    if (m.angry > 0) --m.angry;
    const bool targetable = a.in.playerTargetable && a.distSq < 100.0;
    if (m.angry > 0 && targetable && a.in.difficulty > 0) {
        a.lookAt(a.in.player[0], a.in.playerEyeY, a.in.player[2]);
        swimTo(a, a.in.player[0], a.in.player[1] + 0.5, a.in.player[2], 0.3);
        if (a.distSq < 3.0 && m.attackCooldown <= 0) {
            m.attackCooldown = 20;
            a.hurtPlayer(m.species->attack, 0.4f);
            a.sound("entity.dolphin.attack", 1.0f, 1.0f);
        }
        return;
    }
    if (targetable && playerInWater(a)) {
        a.lookAt(a.in.player[0], a.in.playerEyeY, a.in.player[2]);
        if (a.distSq > 6.0) swimTo(a, a.in.player[0], a.in.player[1], a.in.player[2], 0.25);
        if (m.age % 40 == 0) a.effectPlayer("dolphins_grace", 100, 0);
        return;
    }
    swimAround(a, 0.3);
    const int x = static_cast<int>(std::floor(m.x)), y = static_cast<int>(std::floor(m.y)), z = static_cast<int>(std::floor(m.z));
    if (a.randomInt(300) == 0 && !wet(a.level, x, y + 2, z) && !mobBlocks(a.level.block(x, y + 2, z))) {
        m.vy = 0.65;
        a.sound("entity.dolphin.jump", 1.0f, 1.0f);
    }
}

void swimmer(MobActs& a) {
    Mob& m = a.m;
    if (!m.inWater) {
        beached(a);
        return;
    }
    const std::string_view id = m.species->id;
    if (id == "dolphin") return dolphin(a);
    if (m.hurtTime == 9 && (id == "squid" || id == "glow_squid")) a.mobs.emitAround(m, id == "squid" ? "squid_ink" : "glow_squid_ink", 20);
    swimAround(a, swimSpeed(id));
}

}  // namespace

bool tickSpecialBrain(MobActs& a) {
    if ((a.m.species->traits & kMobCube) != 0) {
        cube(a);
        return true;
    }
    if ((a.m.species->traits & kMobSwims) != 0) {
        swimmer(a);
        return true;
    }
    return false;
}

}  // namespace falcon
