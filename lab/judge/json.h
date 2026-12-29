// One JSON object, written key by key in the order given. Only what the judge's answer needs.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace judge {

class Json {
public:
    Json& Number(std::string_view key, double value);
    Json& Text(std::string_view key, std::string_view value);
    Json& Object(std::string_view key, const Json& value);
    Json& List(std::string_view key, const std::vector<Json>& values);

    std::string str() const { return text_ + "}"; }

private:
    void Key(std::string_view key);

    std::string text_ = "{";
};

// The text between quotes, with what JSON forbids written as escapes.
std::string Quoted(std::string_view text);

}  // namespace judge
