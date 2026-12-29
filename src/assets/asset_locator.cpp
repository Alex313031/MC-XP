#include "falcon/assets/asset_locator.hpp"

#include "falcon/platform/dirs.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

namespace falcon {
namespace fs = std::filesystem;

namespace {

constexpr const char* kRequiredFiles[] = {
    "minecraft/textures/gui/title/minecraft.png",
    "minecraft/textures/gui/title/edition.png",
    "minecraft/textures/gui/title/background/panorama_0.png",
    "minecraft/textures/gui/sprites/widget/button.png",
    "minecraft/textures/font/ascii.png",
    "minecraft/font/default.json",
    "minecraft/lang/en_us.json",
    "minecraft/texts/splashes.txt",
};

// Accept both ".../assets" and ".../assets/minecraft".
fs::path normalizeRoot(fs::path p) {
    p = p.lexically_normal();
    if (!p.has_filename()) p = p.parent_path();
    if (p.filename() == "minecraft" && fs::exists(p / "textures")) p = p.parent_path();
    return p;
}

std::string describe(const fs::path& p) { return p.generic_string(); }

}  // namespace

bool isValidAssetRoot(const fs::path& root) {
    std::error_code ec;
    return std::ranges::all_of(kRequiredFiles, [&](const char* rel) {
        return fs::is_regular_file(root / rel, ec);
    });
}

AssetSearchResult locateAssets(const std::optional<fs::path>& explicitDir) {
    AssetSearchResult result;

    const auto tryAuthoritative = [&](const fs::path& dir, const std::string& source) {
        const fs::path root = normalizeRoot(dir);
        if (isValidAssetRoot(root)) {
            result.location = AssetLocation{root, source};
        } else {
            result.notes.push_back(source + ": " + describe(root) +
                                   " is missing required menu assets");
        }
    };

    if (explicitDir) {
        tryAuthoritative(*explicitDir, "--assets");
        return result;
    }
    if (const char* env = std::getenv("FALCON_ASSETS_DIR"); env != nullptr && *env != '\0') {
        tryAuthoritative(env, "FALCON_ASSETS_DIR");
        return result;
    }

    // A portable copy: the game's files beside the program, in game/<version>/ (assets/, data/ and the data tables, as
    // tools/export_data_tables.sh writes them). 26.4 first, then whatever version is there.
    const auto findIn = [&](const fs::path& game, const std::string& where) {
        const fs::path own = normalizeRoot(game / "26.4" / "assets");
        if (isValidAssetRoot(own)) {
            result.location = AssetLocation{own, where + " 26.4 game assets"};
            return true;
        }
        std::error_code ec;
        for (fs::directory_iterator version(game, ec), end; !ec && version != end; version.increment(ec)) {
            std::error_code dirEc;
            if (!version->is_directory(dirEc)) continue;
            const fs::path assets = normalizeRoot(version->path() / "assets");
            if (!isValidAssetRoot(assets)) continue;
            result.location = AssetLocation{assets, where + " " + version->path().filename().string() + " game assets"};
            return true;
        }
        return false;
    };
    if (const auto beside = executableDir()) {
        if (findIn(*beside / "game", "the game folder beside the program:")) return result;
    }

#ifndef _WIN32
    result.notes.push_back("no assets folder was given (--assets <folder>, or FALCON_ASSETS_DIR; the Falcon launcher passes it) and there is no game/<version>/assets beside the program");
    return result;
#else
    // 1. The Falcon launcher's own install: %LOCALAPPDATA%\Falcon\game\26.4\assets. The launcher downloads and
    //    unpacks the game here, and the data tables (registries.json, data/, ...) sit next to the assets folder, which
    //    is also where the client's default --data looks. This is the normal fallback when Falcon.exe is started
    //    directly rather than through the launcher (which passes --assets itself).
    // %APPDATA%\Falcon is looked in too (it is Falcon's folder where Windows has no %LOCALAPPDATA%).
    std::vector<fs::path> falconDirs;
    if (const auto falcon = falconDataDir()) falconDirs.push_back(*falcon);
    if (const char* appdata = std::getenv("APPDATA"); appdata != nullptr && *appdata != '\0') {
        const fs::path roaming = fs::path(appdata) / "Falcon";
        if (falconDirs.empty() || falconDirs.front() != roaming) falconDirs.push_back(roaming);
    }
    for (const fs::path& falcon : falconDirs) {
        if (findIn(falcon / "game", "the Falcon launcher's")) return result;
    }

    // 2. A launcher that unpacks a version keeps its files inside its own build folders, in a layout that is the same for all of them:
    // %APPDATA%\<launcher>\versions\<build>\.local\<client>\<version>\assets. A plain .minecraft\assets (packed indexes + objects) is
    // not enough: the menu needs the unpacked textures, so only an unpacked tree passes isValidAssetRoot. The newest such tree on this
    // PC is used as a development fallback. No launcher is named: whichever ones are installed are looked in.
    std::optional<fs::path> best;
    fs::file_time_type bestTime{};
    std::string bestSource;
    const auto consider = [&](const fs::path& candidate, const std::string& source) {
        const fs::path root = normalizeRoot(candidate);
        if (!isValidAssetRoot(root)) return;
        std::error_code timeEc;
        const auto t = fs::last_write_time(root, timeEc);
        if (!best || (!timeEc && t > bestTime)) {
            best = root;
            bestSource = source;
            if (!timeEc) bestTime = t;
        }
    };
    if (const auto minecraft = minecraftDir()) consider(*minecraft / "assets", "the unpacked .minecraft assets folder");
    if (const char* appdata = std::getenv("APPDATA"); appdata != nullptr) {
        std::error_code ec;
        for (fs::directory_iterator launcher(appdata, ec), launcherEnd; !ec && launcher != launcherEnd; launcher.increment(ec)) {
            std::error_code dirEc;
            if (!launcher->is_directory(dirEc)) continue;
            const fs::path assets = launcher->path() / "minecraft" / "assets";
            consider(assets, "a launcher's minecraft/assets folder");
            const fs::path versions = launcher->path() / "versions";
            std::error_code versionEc;
            for (fs::directory_iterator build(versions, versionEc), buildEnd; !versionEc && build != buildEnd; build.increment(versionEc)) {
                std::error_code buildEc;
                if (!build->is_directory(buildEc)) continue;
                const fs::path unpacked = build->path() / ".local";
                std::error_code localEc;
                for (fs::directory_iterator client(unpacked, localEc), clientEnd; !localEc && client != clientEnd; client.increment(localEc)) {
                    std::error_code clientEc;
                    if (!client->is_directory(clientEc)) continue;
                    consider(client->path() / "26.4" / "assets", "an unpacked copy of the 26.4 assets");
                }
            }
        }
        if (best) {
            result.location = AssetLocation{*best, bestSource};
            return result;
        }
        result.notes.push_back("no unpacked 26.4 asset tree was found under " + describe(appdata) + " or " +
                               describe(falconDataDir().value_or(fs::path("%LOCALAPPDATA%\\Falcon"))));
    } else {
        result.notes.push_back("%APPDATA% is not set");
    }
    return result;
#endif
}

}  // namespace falcon
