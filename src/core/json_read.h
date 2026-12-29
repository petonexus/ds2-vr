// Reads JSON that people edit, such as the player's fit and the list of what to check in the headset. core/json.h only
// writes it.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core {

struct JsonValue {
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool yes = false;     // a Bool
    double number = 0;    // a Number
    std::string text;     // a String, in UTF-8
    std::vector<JsonValue> items;                            // an Array
    std::vector<std::pair<std::string, JsonValue>> members;  // an Object, in the order of the file

    bool IsNull() const { return kind == Kind::Null; }
    bool IsBool() const { return kind == Kind::Bool; }
    bool IsNumber() const { return kind == Kind::Number; }
    bool IsString() const { return kind == Kind::String; }
    bool IsArray() const { return kind == Kind::Array; }
    bool IsObject() const { return kind == Kind::Object; }
    // The first member of an object with this key, or null when there is none, or this is not an object.
    const JsonValue* Find(std::string_view key) const;
};

inline constexpr std::size_t kJsonMaxBytes = 1024 * 1024;
inline constexpr int kJsonMaxDepth = 32;  // arrays and objects inside each other

// The whole text must be one value, with nothing after it. A UTF-8 byte order mark first is let by, since Windows tools
// write one. On failure the result is empty and `error` says where, by line and column.
std::optional<JsonValue> ReadJson(std::string_view text, std::string& error);

}  // namespace core
