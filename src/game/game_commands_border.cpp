// The world border: /worldborder (WorldBorderCommand) and what the border does to the player (WorldBorder, LivingEntity.baseTick). The wall itself
// is not drawn.

#include "command_runner.hpp"

#include "falcon/world/day_cycle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace falcon {

namespace {

constexpr double kMaxBorderSize = 59999968.0;  // WorldBorder.MAX_SIZE
constexpr double kMaxCentre = 29999984.0;      // WorldBorder.MAX_CENTER_COORDINATE

// String.format's "%.<places>f", as the command's answers write their numbers.
std::string fixed(double v, int places) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", places, v);
    return buf;
}

}  // namespace

// Its width now: a resize in progress goes linearly from one size to the other (WorldBorder's moving extent).
double GameSession::WorldBorder::sizeAt(long long tick) const {
    if (tick >= endTick || endTick <= startTick) return to;
    return from + (to - from) * static_cast<double>(tick - startTick) / static_cast<double>(endTick - startTick);
}

void GameSession::tickBorder() {
    const double half = border_.sizeAt(gameTime_) * 0.5;
    const double minX = border_.x - half, maxX = border_.x + half, minZ = border_.z - half, maxZ = border_.z + half;
    // How far inside the nearest edge the player stands (below zero: outside).
    const double distance = std::min({player_.x - minX, maxX - player_.x, player_.z - minZ, maxZ - player_.z});
    const double halfWidth = 0.3;
    // It holds back whoever walks into it from inside, as its collision shape does; one already well outside is left there and hurt.
    if (borderDistance_ >= 0.0 && distance < halfWidth && !player_.spectator) {
        if (player_.x < minX + halfWidth || player_.x > maxX - halfWidth) {
            player_.x = std::clamp(player_.x, minX + halfWidth, std::max(minX + halfWidth, maxX - halfWidth));
            player_.vx = 0.0;
        }
        if (player_.z < minZ + halfWidth || player_.z > maxZ - halfWidth) {
            player_.z = std::clamp(player_.z, minZ + halfWidth, std::max(minZ + halfWidth, maxZ - halfWidth));
            player_.vz = 0.0;
        }
        borderDistance_ = std::max(0.0, distance);
        return;
    }
    borderDistance_ = distance;
    const double beyond = distance + border_.safeZone;
    if (beyond < 0.0 && border_.damagePerBlock > 0.0 && survivalBars() && !dead_) {
        const double amount = std::max(1.0, std::floor(-beyond * border_.damagePerBlock));
        hurt(static_cast<float>(amount), false, true, DamageKind::Generic, "outsideBorder");
    }
}

void CommandRunner::worldBorderCommand() {
    GameSession::WorldBorder& border = s.border_;
    const double size = border.sizeAt(s.gameTime_);
    const auto number = [](double v) { return fixed(v, 1); };
    if (has("get")) {
        result = static_cast<int>(std::floor(size + 0.5));
        return say(tr("commands.worldborder.get", {std::to_string(result)}));
    }
    if (has("center")) {
        const std::string pos = arg("pos");
        const std::size_t space = pos.find(' ');
        if (space == std::string::npos) return fail(tr("argument.pos2d.incomplete"));
        const auto read = [](const std::string& word, double base) {
            if (!word.empty() && word[0] == '~') return base + std::atof(word.c_str() + 1);
            const double v = std::atof(word.c_str());
            return word.find('.') == std::string::npos ? v + 0.5 : v;  // (a whole number means the middle of that block)
        };
        const double x = read(pos.substr(0, space), origin.x), z = read(pos.substr(space + 1), origin.z);
        if (x == border.x && z == border.z) return fail(tr("commands.worldborder.center.failed"));
        if (std::abs(x) > kMaxCentre || std::abs(z) > kMaxCentre) return fail(tr("commands.worldborder.set.failed.far", {number(kMaxCentre)}));
        border.x = x;
        border.z = z;
        s.borderDistance_ = -1.0;  // (moved under the player: whoever is now outside is outside)
        return say(tr("commands.worldborder.center.success", {fixed(x, 2), fixed(z, 2)}));
    }
    if (has("damage")) {
        if (has("amount")) {
            const double amount = std::atof(arg("damagePerBlock").c_str());
            if (amount == border.damagePerBlock) return fail(tr("commands.worldborder.damage.amount.failed"));
            border.damagePerBlock = amount;
            return say(tr("commands.worldborder.damage.amount.success", {fixed(amount, 2)}));
        }
        const double distance = std::atof(arg("distance").c_str());
        if (distance == border.safeZone) return fail(tr("commands.worldborder.damage.buffer.failed"));
        border.safeZone = distance;
        return say(tr("commands.worldborder.damage.buffer.success", {fixed(distance, 2)}));
    }
    if (has("warning")) {
        // (kept and reported; the warning tint itself is not drawn)
        const bool time = has("time");
        int value = std::atoi(arg("distance").c_str());
        if (time) {
            const auto ticks = daycycle::parseTime(arg("time"));
            if (!ticks) return fail("Invalid time '" + arg("time") + "'");
            value = static_cast<int>(*ticks);
        }
        int& kept = time ? border.warningTime : border.warningBlocks;
        const std::string key = std::string("commands.worldborder.warning.") + (time ? "time" : "distance");
        if (kept == value) return fail(tr(key + ".failed"));
        kept = value;
        result = value;
        return say(tr(key + ".success", {std::to_string(time ? value / 20 : value)}));
    }
    const double wanted = std::atof(arg("distance").c_str()) + (has("add") ? size : 0.0);
    long long ticks = 0;
    if (find("time") != nullptr) {
        const auto parsed = daycycle::parseTime(arg("time"));
        if (!parsed) return fail("Invalid time '" + arg("time") + "'");
        ticks = static_cast<long long>(*parsed);
    }
    if (wanted == size) return fail(tr("commands.worldborder.set.failed.nochange"));
    if (wanted < 1.0) return fail(tr("commands.worldborder.set.failed.small"));
    if (wanted > kMaxBorderSize) return fail(tr("commands.worldborder.set.failed.big", {number(kMaxBorderSize)}));
    border.from = ticks > 0 ? size : wanted;
    border.to = wanted;
    border.startTick = s.gameTime_;
    border.endTick = s.gameTime_ + ticks;
    result = static_cast<int>(wanted - size);
    if (ticks == 0) return say(tr("commands.worldborder.set.immediate", {number(wanted)}));
    say(tr(wanted > size ? "commands.worldborder.set.grow" : "commands.worldborder.set.shrink", {number(wanted), std::to_string(ticks / 20)}));
}

}  // namespace falcon
