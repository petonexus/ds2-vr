// Writes one line of JSON, for the answers tools read.
#pragma once

#include <cmath>
#include <concepts>
#include <cstdio>
#include <string>
#include <string_view>

namespace core {

inline std::string JsonText(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto code = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (code < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof escaped, "\\u%04x", code);
            out += escaped;
        } else {
            out += c;
        }
    }
    return out + "\"";
}

// Json().Add("ok", true).Add("frames", 12).Text() is {"ok": true, "frames": 12}
class Json {
public:
    Json& Add(std::string_view key, std::string_view text) { return Raw(key, JsonText(text)); }
    Json& Add(std::string_view key, const char* text) { return Raw(key, JsonText(text)); }
    Json& Add(std::string_view key, std::same_as<bool> auto yes) { return Raw(key, yes ? "true" : "false"); }
    Json& Add(std::string_view key, std::integral auto number)
        requires(!std::same_as<decltype(number), bool>)
    {
        return Raw(key, std::to_string(number));
    }
    Json& Add(std::string_view key, std::floating_point auto number) {
        char text[32];
        std::snprintf(text, sizeof text, "%.9g", static_cast<double>(number));
        return Raw(key, std::isfinite(number) ? text : "null");
    }
    // `value` is JSON already, such as another Json's Text().
    Json& Raw(std::string_view key, std::string_view value) {
        body_ += (body_.empty() ? "" : ", ") + JsonText(key) + ": ";
        body_ += value;
        return *this;
    }
    std::string Text() const { return "{" + body_ + "}"; }

private:
    std::string body_;
};

// The text under `key` in one line of JSON written by Json, or "" when it is not there.
inline std::string JsonString(std::string_view json, std::string_view key) {
    const auto token = JsonText(key) + ": \"";
    const auto start = json.find(token);
    std::string out;
    if (start == std::string_view::npos) return out;
    for (auto i = start + token.size(); i < json.size() && json[i] != '"'; ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        out += json[i];
    }
    return out;
}

}  // namespace core
