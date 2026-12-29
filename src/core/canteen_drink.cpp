#include "core/canteen_drink.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <system_error>

namespace core {

CanteenWord ReadCanteenWord(std::string_view reply) {
    if (!reply.starts_with("{\"ok\": true, \"fresh\": true")) return {};
    const auto says = [&](std::string_view key) { return reply.find(key) != reply.npos; };
    const auto number = [&](std::string_view key) -> std::optional<float> {
        const auto at = reply.find(key);
        float value = 0;
        if (at == reply.npos) return {};
        const auto text = reply.substr(at + key.size());
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && std::isfinite(value) ? std::optional(value) : std::nullopt;
    };
    using Lack = CanteenWord::Lack;
    const auto lack = !says("\"carried\": true") ? Lack::Canteen : !says("\"walks\": true") ? Lack::Feet
                    : number("\"water\": ").value_or(0) > 0 ? Lack::None : Lack::Water;
    return {lack, says("\"drinks\": true"), number("\"left\": ")};
}

std::string CanteenMiss::Text() const {
    static constexpr const char* kWhy[]{"", "it did not come again within 4 s", "it was open on the way", "the other hand was closed",
                                        "the hands had something else to do", "the canteen comes into the left one", "he drinks already"};
    static constexpr const char* kLack[]{"", "the game has not answered", "he has none on him", "he does not stand on his feet",
                                         "there is no water in it"};
    const char* words = why == Why::Lacks ? kLack[static_cast<std::size_t>(word.lack)] : kWhy[static_cast<std::size_t>(why)];
    char again[48] = "", text[224];
    if (next && *next < 1) std::snprintf(again, sizeof again, ", and then no nearer than %.0f cm", *next * 100);
    std::snprintf(text, sizeof text, "the %s hand came to the mouth %s, %.0f cm from it%s, and drinks nothing: %s", why == Why::Right ? "right" : "left",
                  next ? "once" : "twice", mouth * 100, again, words);
    return text;
}

}  // namespace core
