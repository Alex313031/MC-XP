#include "falcon/game/snbt.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace falcon {

namespace {

constexpr int kMaxDepth = 64;

bool bare(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-' || c == '.' || c == '+'; }

struct Reader {
    std::string_view text;
    std::size_t at = 0;
    bool failed = false;

    void skip() {
        while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at])) != 0) ++at;
    }
    bool take(char c) {
        skip();
        if (at < text.size() && text[at] == c) {
            ++at;
            return true;
        }
        return false;
    }
    std::string quoted() {
        const char quote = text[at++];
        std::string out;
        while (at < text.size() && text[at] != quote) {
            char c = text[at++];
            if (c == '\\' && at < text.size()) {
                c = text[at++];
                if (c == 'n') c = '\n';
                else if (c == 't') c = '\t';
                else if (c == 'r') c = '\r';
                else if (c == 's') c = ' ';
            }
            out += c;
        }
        if (at >= text.size()) failed = true;
        else ++at;
        return out;
    }
    std::string word() {
        const std::size_t start = at;
        while (at < text.size() && bare(text[at])) ++at;
        return std::string(text.substr(start, at - start));
    }
    std::string key() {
        skip();
        if (at < text.size() && (text[at] == '"' || text[at] == '\'')) return quoted();
        const std::string out = word();
        if (out.empty()) failed = true;
        return out;
    }

    // An unquoted token: a number with its suffix, true or false, or else a string.
    static NbtTag scalar(const std::string& token) {
        if (token == "true" || token == "false") return NbtTag::ofBool(token == "true");
        NbtTag out = NbtTag::ofString(token);
        const char first = token[0];
        if (!(std::isdigit(static_cast<unsigned char>(first)) != 0 || first == '-' || first == '+' || first == '.')) return out;
        std::string number = token;
        const char suffix = static_cast<char>(std::tolower(static_cast<unsigned char>(number.back())));
        if (suffix == 'b' || suffix == 's' || suffix == 'l' || suffix == 'f' || suffix == 'd') number.pop_back();
        if (number.empty()) return out;
        char* end = nullptr;
        const bool whole = number.find_first_of(".eE") == std::string::npos;
        if (whole && suffix != 'f' && suffix != 'd') {
            errno = 0;
            const long long v = std::strtoll(number.c_str(), &end, 10);
            if (*end != '\0' || errno != 0) return out;
            const NbtTag::Type type = suffix == 'b' ? NbtTag::Type::Byte : suffix == 's' ? NbtTag::Type::Short : suffix == 'l' ? NbtTag::Type::Long : NbtTag::Type::Int;
            return NbtTag::ofInteger(type, v);
        }
        if (suffix == 'b' || suffix == 's' || suffix == 'l') return out;
        const double v = std::strtod(number.c_str(), &end);
        if (*end != '\0' || !std::isfinite(v)) return out;
        NbtTag real;
        real.type = suffix == 'f' ? NbtTag::Type::Float : NbtTag::Type::Double;
        real.real = v;
        return real;
    }

    NbtTag value(int depth) {
        NbtTag out;
        skip();
        if (depth > kMaxDepth || at >= text.size()) {
            failed = true;
            return out;
        }
        const char c = text[at];
        if (c == '{') {
            ++at;
            out = NbtTag::compound();
            if (take('}')) return out;
            while (!failed) {
                std::string name = key();
                if (!take(':')) failed = true;
                if (failed) break;
                out.put(std::move(name), value(depth + 1));
                if (take('}')) break;
                if (!take(',')) failed = true;
                else if (take('}')) break;  // (a trailing comma is allowed)
            }
            return out;
        }
        if (c == '[') {
            ++at;
            skip();
            if (at + 1 < text.size() && (text[at] == 'B' || text[at] == 'I' || text[at] == 'L') && text[at + 1] == ';') {
                out.type = text[at] == 'B' ? NbtTag::Type::ByteArray : text[at] == 'I' ? NbtTag::Type::IntArray : NbtTag::Type::LongArray;
                at += 2;
                if (take(']')) return out;
                do {
                    const NbtTag item = value(depth + 1);
                    if (!item.isInteger()) failed = true;
                    out.numbers.push_back(item.integer);
                } while (!failed && take(','));
                if (!take(']')) failed = true;
                return out;
            }
            out.type = NbtTag::Type::List;
            if (take(']')) return out;
            while (!failed) {
                out.items.push_back(value(depth + 1));
                if (take(']')) break;
                if (!take(',')) failed = true;
                else if (take(']')) break;
            }
            return out;
        }
        if (c == '"' || c == '\'') return NbtTag::ofString(quoted());
        const std::string token = word();
        if (token.empty()) {
            failed = true;
            return out;
        }
        return scalar(token);
    }
};

std::string quote(const std::string& s) {
    const char mark = s.find('"') != std::string::npos && s.find('\'') == std::string::npos ? '\'' : '"';
    std::string out(1, mark);
    for (const char c : s) {
        if (c == mark || c == '\\') out += '\\';
        out += c;
    }
    return out + mark;
}

// The shortest text that reads back as the same number, with the point Java always writes.
std::string number(double v, bool single) {
    char buf[64];
    for (int digits = 1; digits <= 17; ++digits) {
        std::snprintf(buf, sizeof buf, "%.*g", digits, v);
        const double back = std::strtod(buf, nullptr);
        if (single ? static_cast<float>(back) == static_cast<float>(v) : back == v) break;
    }
    std::string out = buf;
    if (out.find_first_of(".eEn") == std::string::npos) out += ".0";
    return out;
}

}  // namespace

std::optional<NbtTag> parseSnbt(std::string_view text) {
    Reader reader{text};
    NbtTag out = reader.value(0);
    reader.skip();
    if (reader.failed || reader.at != text.size()) return std::nullopt;
    return out;
}

std::string toSnbt(const NbtTag& tag) {
    const auto joined = [](const std::vector<std::string>& parts, const std::string& open, const char* close) {
        std::string out = open;
        for (std::size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : ", ") + parts[i];
        return out + close;
    };
    std::vector<std::string> parts;
    switch (tag.type) {
        case NbtTag::Type::End: return "";
        case NbtTag::Type::Byte: return std::to_string(tag.integer) + "b";
        case NbtTag::Type::Short: return std::to_string(tag.integer) + "s";
        case NbtTag::Type::Int: return std::to_string(tag.integer);
        case NbtTag::Type::Long: return std::to_string(tag.integer) + "L";
        case NbtTag::Type::Float: return number(tag.real, true) + "f";
        case NbtTag::Type::Double: return number(tag.real, false) + "d";
        case NbtTag::Type::String: return quote(tag.text);
        case NbtTag::Type::List:
            for (const NbtTag& item : tag.items) parts.push_back(toSnbt(item));
            return joined(parts, "[", "]");
        case NbtTag::Type::ByteArray:
        case NbtTag::Type::IntArray:
        case NbtTag::Type::LongArray: {
            const bool bytes = tag.type == NbtTag::Type::ByteArray, longs = tag.type == NbtTag::Type::LongArray;
            for (const std::int64_t n : tag.numbers) parts.push_back(std::to_string(n) + (bytes ? "B" : longs ? "L" : ""));
            return joined(parts, bytes ? "[B; " : longs ? "[L; " : "[I; ", "]");
        }
        case NbtTag::Type::Compound:
            for (const auto& [name, value] : tag.fields) {
                const bool plain = !name.empty() && std::all_of(name.begin(), name.end(), bare);
                parts.push_back((plain ? name : quote(name)) + ": " + toSnbt(value));
            }
            return joined(parts, "{", "}");
    }
    return "";
}

}  // namespace falcon
