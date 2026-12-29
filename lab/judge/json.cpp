#include "json.h"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace judge {

std::string Quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char escape[8];
            std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(c));
            out += escape;
        } else {
            out += c;
        }
    }
    return out + '"';
}

void Json::Key(std::string_view key) {
    if (text_.size() > 1) text_ += ", ";
    text_ += Quoted(key) + ": ";
}

Json& Json::Number(std::string_view key, double value) {
    Key(key);
    char digits[40];
    // A number the measurement could not make is null, never a made-up zero.
    if (!std::isfinite(value)) {
        text_ += "null";
    } else if (value == std::floor(value) && std::fabs(value) < 1e9) {
        text_.append(digits, std::to_chars(digits, digits + sizeof digits, static_cast<long long>(value)).ptr);
    } else {
        text_.append(digits, std::to_chars(digits, digits + sizeof digits, value, std::chars_format::general, 5).ptr);
    }
    return *this;
}

Json& Json::Text(std::string_view key, std::string_view value) {
    Key(key);
    text_ += Quoted(value);
    return *this;
}

Json& Json::Object(std::string_view key, const Json& value) {
    Key(key);
    text_ += value.str();
    return *this;
}

Json& Json::List(std::string_view key, const std::vector<Json>& values) {
    Key(key);
    text_ += '[';
    for (std::size_t i = 0; i < values.size(); ++i) text_ += (i ? ", " : "") + values[i].str();
    text_ += ']';
    return *this;
}

}  // namespace judge
