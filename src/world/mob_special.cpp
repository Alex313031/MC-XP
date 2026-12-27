// The wits of the species that do not fit the shared ones (walk, strike, shoot): each is a short form of the game's goals for it.
#include "mob_brain.hpp"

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

}  // namespace

bool tickSpecialBrain(MobActs& a) {
    if ((a.m.species->traits & kMobCube) != 0) {
        cube(a);
        return true;
    }
    return false;
}

}  // namespace falcon
