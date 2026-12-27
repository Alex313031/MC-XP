#pragma once

// SNBT, the text form of NBT that commands take and print (TagParser and StringTagVisitor), and NBT paths ("Pos[0]", "a.b{c:1}").

#include "falcon/assets/nbt.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace falcon {

// Nullopt when the text is not one whole SNBT value.
[[nodiscard]] std::optional<NbtTag> parseSnbt(std::string_view text);
// "{Health: 20.0f, Pos: [1.0d, 2.0d, 3.0d]}".
[[nodiscard]] std::string toSnbt(const NbtTag& tag);

}  // namespace falcon
