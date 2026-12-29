#include "falcon/platform/dirs.hpp"

#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace falcon {

namespace {

// An environment variable that is set to something.
std::optional<std::filesystem::path> environmentPath(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return std::nullopt;
    return std::filesystem::path(value);
}

}  // namespace

std::optional<std::filesystem::path> minecraftDir() {
#ifdef _WIN32
    if (const auto appData = environmentPath("APPDATA")) return *appData / ".minecraft";
    return std::nullopt;
#elif defined(__APPLE__)
    // Where the game itself keeps it on a Mac.
    if (const auto home = environmentPath("HOME")) return *home / "Library" / "Application Support" / "minecraft";
    return std::nullopt;
#else
    if (const auto home = environmentPath("HOME")) return *home / ".minecraft";
    return std::nullopt;
#endif
}

std::optional<std::filesystem::path> falconDataDir() {
#ifdef _WIN32
    if (const auto local = environmentPath("LOCALAPPDATA")) return *local / "Falcon";
    // Windows XP and Server 2003 (NT 5.x) and older have no LOCALAPPDATA: Falcon's folder is %APPDATA%\Falcon there (the launcher's too).
    // Earlier XP builds kept it where the variable would point ("Local Settings\Application Data" of the profile, under a name that
    // follows the system's language: the shell is asked for it). A folder that is already there goes on being used.
    wchar_t folder[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, folder)) && folder[0] != L'\0') {
        const std::filesystem::path earlier = std::filesystem::path(folder) / "Falcon";
        std::error_code ec;
        if (std::filesystem::is_directory(earlier, ec)) return earlier;
    }
    if (const auto appData = environmentPath("APPDATA")) return *appData / "Falcon";
    return std::nullopt;
#elif defined(__APPLE__)
    // A Mac's own place for a program's data, as the game itself uses it.
    if (const auto home = environmentPath("HOME")) return *home / "Library" / "Application Support" / "Falcon";
    return std::nullopt;
#else
    // The XDG rule: $XDG_DATA_HOME when it is an absolute path, else ~/.local/share.
    if (const auto data = environmentPath("XDG_DATA_HOME"); data && data->is_absolute()) return *data / "Falcon";
    if (const auto home = environmentPath("HOME")) return *home / ".local" / "share" / "Falcon";
    return std::nullopt;
#endif
}

std::optional<std::filesystem::path> executableDir() {
#ifdef _WIN32
    wchar_t file[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, file, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::nullopt;
    return std::filesystem::path(file).parent_path();
#elif defined(__linux__)
    std::error_code ec;
    const std::filesystem::path file = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec || file.empty()) return std::nullopt;
    return file.parent_path();
#else
    return std::nullopt;
#endif
}

}  // namespace falcon
