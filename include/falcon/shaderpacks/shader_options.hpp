#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace falcon {

// One setting of a shader pack, written in its GLSL as Iris and OptiFine read it: `#define NAME value // [a b c]`,
// `const float name = value; // [a b c]`, or a `#define NAME` / `//#define NAME` switch that some #ifdef asks about.
struct ShaderOption {
    std::string name;
    std::string label;                 // the pack's lang file's word for it, else the name
    std::string value;                 // what the pack ships with ("true" / "false" for a switch)
    std::vector<std::string> choices;  // {"false", "true"} for a switch
    std::vector<std::string> labels;   // one for each choice
    bool toggle = false;
};

// The options of a pack from its GLSL files (name, text). `screens` is shaders.properties: when it has "screen" lines, only the
// options they list are shown. `lang` is shaders/lang/en_us.lang. In the order they are first written.
[[nodiscard]] std::vector<ShaderOption> parseShaderOptions(const std::vector<std::pair<std::string, std::string>>& files, const std::string& screens,
                                                           const std::string& lang);
// A file's text with the chosen values written into its option lines.
[[nodiscard]] std::string applyShaderOptions(const std::string& text, const std::map<std::string, std::string>& chosen);

}  // namespace falcon
