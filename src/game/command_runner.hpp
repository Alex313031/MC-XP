#pragma once

// The inside of the chat commands, shared by the game_commands*.cpp files: the parsed line (CommandRunner) with what every command
// needs to read its arguments, pick its targets and answer. Not part of the public headers.

#include "falcon/game/command_tree.hpp"
#include "falcon/game/game_rules.hpp"
#include "falcon/game/game_session.hpp"
#include "falcon/util/text_util.hpp"
#include "falcon/world/mob.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace falcon {

namespace commandtext {

// How far a position may be from zero vertically: the game's own bound, two million chunks up or down.
inline constexpr double kWorldEdge = 20'000'000.0;

inline constexpr const char* kSection = "\xC2\xA7";

inline std::string lowerCase(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string stripNamespace(std::string s) {
    if (s.rfind("minecraft:", 0) == 0) s.erase(0, 10);
    return s;
}

// "Gave %s %s to %s" with its arguments: %s (and %1$s ...) in order.
inline std::string fill(std::string pattern, const std::vector<std::string>& args) {
    std::string out;
    std::size_t next = 0;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != '%' || i + 1 >= pattern.size()) {
            out += pattern[i];
            continue;
        }
        if (pattern[i + 1] == '%') {
            out += '%';
            ++i;
        } else if (pattern[i + 1] == 's') {
            if (next < args.size()) out += args[next++];
            ++i;
        } else if (std::isdigit(static_cast<unsigned char>(pattern[i + 1])) && i + 3 < pattern.size() && pattern[i + 2] == '$' && pattern[i + 3] == 's') {
            const std::size_t n = static_cast<std::size_t>(pattern[i + 1] - '1');
            if (n < args.size()) out += args[n];
            i += 3;
        } else {
            out += pattern[i];
        }
    }
    return out;
}

inline std::string decimals(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%f", v);
    return buf;
}

}  // namespace commandtext

using namespace commandtext;

struct CommandRunner {
    explicit CommandRunner(GameSession& session, std::string commandName = std::string()) : s(session), command(std::move(commandName)) {}

    GameSession& s;
    std::vector<std::string> literals;                       // the words typed as they are
    std::vector<std::pair<std::string, std::string>> args;   // argument node name -> its text
    std::string command;                                     // "give"
    // Who and where the command is run from: the player who typed it, or what /execute's `as` and `positioned` left. Relative ~ coordinates
    // and the distance selector are measured from here, and @s is this entity.
    bool selfIsPlayer = true;
    int selfMob = 0;
    std::string selfName;  // the executor's name when it is a mob ("Zombie"), empty for the player
    GameSession::CommandOrigin origin;

    // ---- output ----
    // A command's answer (sendSuccess): not shown while the game rule send_command_feedback is off. Failures always are.
    void say(const std::string& text) {
        if (s.gameRuleOn("send_command_feedback")) s.addChatMessage(text);
    }
    void fail(const std::string& text) { s.addChatMessage(std::string(kSection) + "c" + text); }
    [[nodiscard]] std::string tr(const std::string& key, const std::vector<std::string>& values = {}) const { return fill(s.services_.language.get(key), values); }
    // A command Falcon does not carry out. The game part it would need is named rather than said to be missing: a player reading the chat learns which
    // place in the game it belongs to, and which ones are simply not reimplemented.
    void unsupported(const std::string& what) {
        std::string name = what.rfind("/", 0) == 0 ? what.substr(1) : what;
        if (const std::size_t space = name.find(' '); space != std::string::npos) name.erase(space);
        const char* needs = "a part of the game Falcon does not have";
        if (name == "scoreboard" || name == "team" || name == "teammsg" || name == "trigger" || name == "execute") needs = "that part of the scoreboard";
        else if (name == "datapack" || name == "function" || name == "reload" || name == "schedule" || name == "return" || name == "debug" || name == "jfr" ||
                 name == "perf" || name == "test") needs = "data packs and functions";
        else if (name == "worldborder") needs = "a world border";
        else if (name == "dialog") needs = "the windows a server keeps";
        else if (name == "whitelist" || name == "ban" || name == "ban-ip" || name == "banlist" || name == "pardon" || name == "pardon-ip" || name == "kick" ||
                 name == "op" || name == "deop" || name == "setidletimeout" || name == "stop" || name == "save-on" || name == "save-off" || name == "publish" ||
                 name == "unpublish" || name == "transfer" || name == "list") needs = "a server";
        else if (name == "waypoint") needs = "waypoints";
        else if (name == "ride" || name == "swing") needs = "an entity's own riding and animation";
        else if (name == "place") needs = "the feature and template placement";
        else if (name == "fillbiome") needs = "a biome over a whole volume";
        else if (name == "forceload") needs = "chunks a server keeps loaded";

        else if (name == "data" || name == "compute") needs = "the NBT of blocks and entities";
        else if (name == "fetchprofile" || name == "version" || name == "posteffect") needs = "what only a server knows";
        fail("Falcon cannot run " + what + " yet: it needs " + needs);
    }

    // ---- arguments ----
    [[nodiscard]] const std::string* find(const std::string& name) const {
        for (const auto& a : args) {
            if (a.first == name) return &a.second;
        }
        return nullptr;
    }
    [[nodiscard]] bool has(const std::string& literal) const { return std::find(literals.begin(), literals.end(), literal) != literals.end(); }
    [[nodiscard]] std::string arg(const std::string& name, const std::string& fallback = "") const {
        const std::string* v = find(name);
        return v != nullptr ? *v : fallback;
    }

    // ---- selectors ----
    struct Selector {
        char kind = 'N';  // s p a r e n, or N for a name
        std::string name;
        std::map<std::string, std::string> options;
        std::string error;
    };
    [[nodiscard]] Selector selector(const std::string& text) const {
        Selector sel;
        if (text.empty() || text[0] != '@') {
            sel.name = text;
            return sel;
        }
        sel.kind = text.size() > 1 ? text[1] : 's';
        if (text.size() > 3 && text[2] == '[') {
            const std::string inner = text.substr(3, text.size() - 4);
            std::size_t start = 0;
            int depth = 0;
            for (std::size_t i = 0; i <= inner.size(); ++i) {
                if (i < inner.size() && (inner[i] == '[' || inner[i] == '{')) ++depth;
                if (i < inner.size() && (inner[i] == ']' || inner[i] == '}')) --depth;
                if (i == inner.size() || (inner[i] == ',' && depth == 0)) {
                    std::string pair = inner.substr(start, i - start);
                    start = i + 1;
                    while (!pair.empty() && pair.front() == ' ') pair.erase(0, 1);
                    while (!pair.empty() && pair.back() == ' ') pair.pop_back();
                    if (pair.empty()) continue;
                    const std::size_t eq = pair.find('=');
                    if (eq == std::string::npos) {
                        sel.error = "Expected value for option '" + pair + "'";
                        continue;
                    }
                    sel.options[pair.substr(0, eq)] = pair.substr(eq + 1);
                }
            }
        }
        return sel;
    }
    // type=... accepts a name or a !name; true if the kind of entity passes.
    [[nodiscard]] static bool typePasses(const Selector& sel, const std::string& type) {
        const auto it = sel.options.find("type");
        if (it == sel.options.end()) return true;
        std::string wanted = it->second;
        bool negate = false;
        if (!wanted.empty() && wanted[0] == '!') {
            negate = true;
            wanted.erase(0, 1);
        }
        return (stripNamespace(wanted) == type) != negate;
    }
    // distance=..5, 5.., 2..5, 3: of the place the command runs from (the player's feet, or where /execute positioned it); true if the point passes.
    [[nodiscard]] bool distancePasses(const Selector& sel, double x, double y, double z) const {
        const auto it = sel.options.find("distance");
        if (it == sel.options.end()) return true;
        const double d = std::sqrt((x - origin.x) * (x - origin.x) + (y - origin.y) * (y - origin.y) + (z - origin.z) * (z - origin.z));
        const std::string& r = it->second;
        const std::size_t dots = r.find("..");
        if (dots == std::string::npos) return std::fabs(d - std::atof(r.c_str())) < 0.5;
        const std::string lo = r.substr(0, dots), hi = r.substr(dots + 2);
        return (lo.empty() || d >= std::atof(lo.c_str())) && (hi.empty() || d <= std::atof(hi.c_str()));
    }
    [[nodiscard]] bool selectorOptionsKnown(const Selector& sel) {
        for (const auto& [key, value] : sel.options) {
            if (key != "type" && key != "distance" && key != "limit") {
                fail("Falcon does not know the selector option '" + key + "' yet");
                return false;
            }
        }
        if (!sel.error.empty()) {
            fail(sel.error);
            return false;
        }
        return true;
    }

    // ---- who a command acts on ----
    // One thing a selector names: the player, or one of the world's mobs. Its place is what /execute's `at` and `positioned as` take.
    struct Target {
        bool player = true;
        int mobId = 0;
        double x = 0.0, y = 0.0, z = 0.0;
        float yaw = 0.0f, pitch = 0.0f;
        std::string name;
    };
    [[nodiscard]] std::vector<Target> targets(const std::string& text, bool report = true) {
        std::vector<Target> out;
        const Selector sel = selector(text);
        if (!selectorOptionsKnown(sel)) return out;
        const std::vector<Mob>* mobs = s.mobSim_ != nullptr ? &s.mobSim_->mobs() : nullptr;
        const auto playerTarget = [&] { return Target{true, 0, s.player_.x, s.player_.y, s.player_.z, s.player_.yaw, s.player_.pitch, s.services_.playerName}; };
        const auto mobTarget = [&](const Mob& m) {
            return Target{false, m.id, m.x, m.y, m.z, m.yaw, m.headPitch, tr("entity.minecraft." + std::string(m.species->id))};
        };
        if (sel.kind == 'N') {  // a name: the player's, or nothing (mobs have no names here)
            if (lowerCase(sel.name) == lowerCase(s.services_.playerName)) out.push_back(playerTarget());
            else if (report) fail(tr("argument.entity.notfound.player"));
            return out;
        }
        if (sel.kind == 's') {  // this command's own executor (what /execute as left)
            if (selfIsPlayer) {
                if (typePasses(sel, "player") && distancePasses(sel, s.player_.x, s.player_.y, s.player_.z)) out.push_back(playerTarget());
            } else if (const Mob* m = s.mobSim_ != nullptr ? s.mobSim_->find(selfMob) : nullptr; m != nullptr && !m->dead()) {
                if (typePasses(sel, m->species->id) && distancePasses(sel, m->x, m->y, m->z)) out.push_back(mobTarget(*m));
            }
            if (out.empty() && report) fail(tr("argument.entity.notfound.entity"));
            return out;
        }
        const bool wantsMobs = sel.kind == 'e' || sel.kind == 'n';
        // A mob of the world (not the player), with the selector's own filters.
        const auto collectMobs = [&] {
            if (mobs == nullptr) return;
            for (const Mob& m : *mobs) {
                if (m.dead() || !typePasses(sel, m.species->id) || !distancePasses(sel, m.x, m.y, m.z)) continue;
                out.push_back(mobTarget(m));
            }
        };
        if (sel.kind == 'p' || sel.kind == 'a' || sel.kind == 'r') {  // the players: there is one
            if (typePasses(sel, "player") && distancePasses(sel, s.player_.x, s.player_.y, s.player_.z)) out.push_back(playerTarget());
        } else if (wantsMobs) {
            if (typePasses(sel, "player") && distancePasses(sel, s.player_.x, s.player_.y, s.player_.z)) out.push_back(playerTarget());
            collectMobs();
            if (sel.kind == 'n' && out.size() > 1) {  // the nearest one only
                std::stable_sort(out.begin(), out.end(), [&](const Target& a, const Target& b) {
                    const auto d2 = [&](const Target& t) { return (t.x - origin.x) * (t.x - origin.x) + (t.y - origin.y) * (t.y - origin.y) + (t.z - origin.z) * (t.z - origin.z); };
                    return d2(a) < d2(b);
                });
                out.resize(1);
            }
        }
        const auto limit = sel.options.find("limit");
        if (limit != sel.options.end()) {
            const auto n = static_cast<std::size_t>(std::max(0, std::atoi(limit->second.c_str())));
            if (out.size() > n) out.resize(n);
        }
        if (out.empty() && report) fail(tr(wantsMobs ? "argument.entity.notfound.entity" : "argument.entity.notfound.player"));
        return out;
    }
    // True if the selector picks the player; `report` prints the game's "No player was found" otherwise. When it picks only mobs the game's
    // error is that the command takes players and the selector holds other entities, which is what is said here too.
    bool picksPlayer(const std::string& text, bool report = true) {
        const std::vector<Target> picked = targets(text, report);
        for (const Target& t : picked) {
            if (t.player) return true;
        }
        if (!picked.empty() && report) fail(tr("argument.player.entities"));
        return false;
    }

    // ---- positions ----
    struct Pos {
        double x = 0, y = 0, z = 0;
        bool ok = true;
    };
    // Three words: absolute, ~ or ~n (relative to where the command runs from). `block`: whole blocks; otherwise the centre of the block for x and z when they are whole numbers.
    Pos position(const std::string& text, bool block) {
        Pos p;
        std::vector<std::string> words;
        std::size_t start = 0;
        while (start <= text.size()) {
            const std::size_t e = text.find(' ', start);
            words.push_back(text.substr(start, e == std::string::npos ? std::string::npos : e - start));
            if (e == std::string::npos) break;
            start = e + 1;
        }
        if (words.size() != 3) {
            p.ok = false;
            return p;
        }
        const double base[3] = {block ? std::floor(origin.x) : origin.x, block ? std::floor(origin.y) : origin.y, block ? std::floor(origin.z) : origin.z};
        double* out[3] = {&p.x, &p.y, &p.z};
        for (int i = 0; i < 3; ++i) {
            const std::string& w = words[static_cast<std::size_t>(i)];
            if (!w.empty() && w[0] == '^') {
                fail("Falcon does not know local coordinates (^) yet");
                p.ok = false;
                return p;
            }
            if (!w.empty() && w[0] == '~') {
                *out[i] = base[i] + (w.size() > 1 ? std::atof(w.c_str() + 1) : 0.0);
            } else {
                *out[i] = std::atof(w.c_str());
                if (!block && (i == 0 || i == 2) && w.find('.') == std::string::npos) *out[i] += 0.5;
            }
        }
        if (block) {
            p.x = std::floor(p.x);
            p.y = std::floor(p.y);
            p.z = std::floor(p.z);
        }
        return p;
    }

    // ---- blocks ----
    // "oak_stairs[facing=east]{...}" -> a block state; the NBT part is ignored.
    [[nodiscard]] std::optional<Block> blockState(std::string text) const {
        const std::size_t nbt = text.find('{');
        if (nbt != std::string::npos) text.erase(nbt);
        return s.registry_->parse(text);
    }
    // A block predicate for /fill ... replace: an id (any state), an id with properties, or #tag.
    [[nodiscard]] bool matches(Block b, const std::string& filter) const {
        if (filter.empty()) return true;
        if (filter[0] == '#') return s.blockTags_ && s.blockTags_->contains(filter, static_cast<std::size_t>(s.registry_->state(b).block));
        const std::size_t bracket = filter.find('[');
        const std::string id = stripNamespace(filter.substr(0, bracket));
        if (s.registry_->type(b).name != id) return false;
        if (bracket == std::string::npos) return true;
        std::string props = filter.substr(bracket + 1);
        if (!props.empty() && props.back() == ']') props.pop_back();
        std::size_t start = 0;
        while (start < props.size()) {
            std::size_t comma = props.find(',', start);
            if (comma == std::string::npos) comma = props.size();
            const std::string pair = props.substr(start, comma - start);
            start = comma + 1;
            const std::size_t eq = pair.find('=');
            if (eq != std::string::npos && s.registry_->get(b, pair.substr(0, eq)) != pair.substr(eq + 1)) return false;
        }
        return true;
    }

    // ---- the commands ----
    void run();
    void give();
    void clear();
    void kill();
    void gamemode();
    bool moveTarget(const Target& t, double x, double y, double z);
    void turnTarget(const Target& t, float yaw, float pitch);
    bool askedRotation(const Target& t, double x, double y, double z, float& yaw, float& pitch);
    void teleport();
    void rotateCommand();
    void stopwatchCommand();
    void bossbarCommand();
    void scoreboardCommand();
    std::vector<std::string> scoreHolders(const std::string& text);
    void spreadPlayersCommand();
    void setblock();
    void fillBlocks();
    void gamerule();
    void timeCommand();
    void experience();
    void difficulty();
    void summon();
    void spawnpoint(bool world);
    void help();
    void itemReplace();
    void messageCommands();
    void effectCommand();
    void enchant();
    void damageCommand();
    void particleCommand();
    void playSoundCommand();
    void stopSoundCommand();
    void cloneBlocks();
    void randomCommand();
    void tagCommand();
    void locateCommand();
    void titleCommand();
    void advancementCommand();
    void recipeCommand();
    void lootCommand();
    void attributeCommand();
    void tickCommand();
    void spectateCommand();
};

}  // namespace falcon
