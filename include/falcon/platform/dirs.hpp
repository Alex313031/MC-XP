#pragma once

#include <filesystem>
#include <optional>

namespace falcon {

// The folders Falcon looks in, by the rules of the system it runs on.
//
//   Windows   game folder  %APPDATA%\.minecraft              Falcon's own  %LOCALAPPDATA%\Falcon (%APPDATA%\Falcon on XP, as the launcher has it,
//             unless <profile>\Local Settings\Application Data\Falcon is already there: the folder earlier XP builds kept)
//   Linux     game folder  ~/.minecraft                      Falcon's own  $XDG_DATA_HOME/Falcon (~/.local/share/Falcon)
//
// Both are empty when the system gives no place for them (no home folder, no environment).

// The folder of the Minecraft Java Edition game (".minecraft").
[[nodiscard]] std::optional<std::filesystem::path> minecraftDir();

// Falcon's own folder for what it keeps: the launcher's downloads, resource packs, the chat keys.
[[nodiscard]] std::optional<std::filesystem::path> falconDataDir();

// The folder the running program's file is in (a portable copy keeps the game's files beside it, in game/<version>/).
[[nodiscard]] std::optional<std::filesystem::path> executableDir();

}  // namespace falcon
