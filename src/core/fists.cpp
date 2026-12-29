#include "core/fists.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "core/json.h"

namespace core {
namespace {

std::optional<bool> Flag(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (at == reply.npos) return {};
    const auto rest = reply.substr(at + key.size());
    const auto is = [&](std::string_view word) {
        return rest.starts_with(word) && rest.size() > word.size() && (rest[word.size()] == ',' || rest[word.size()] == '}');
    };
    if (is("true")) return true;
    if (is("false")) return false;
    return {};
}

// Two whole numbers, each 0 to 999, or null.
std::array<std::optional<unsigned>, 2> Pair(std::string_view reply, std::string_view key) {
    std::array<std::optional<unsigned>, 2> pair{};
    auto at = reply.find(key);
    if (at == reply.npos) return pair;
    at += key.size();
    for (std::size_t side = 0; side < 2; ++side) {
        const auto stop = reply.find(side ? ']' : ',', at);
        if (stop == reply.npos) break;
        unsigned value = 0;
        const auto read = std::from_chars(reply.data() + at, reply.data() + stop, value);
        if (read.ec == std::errc{} && read.ptr == reply.data() + stop && value < 1000) pair[side] = value;
        at = std::min(stop + 2, reply.size());
    }
    return pair;
}

}  // namespace

std::string FistRequest(std::optional<std::size_t> striking, bool crate) {
    return !striking ? "fists" : std::string(*striking ? "fists right" : "fists left") + (crate ? " crate" : "");
}

std::optional<FistOrder> ParseFists(std::string_view request) {
    if (request == "fists") return FistOrder{};
    if (request == "fists left") return FistOrder{0};
    if (request == "fists right") return FistOrder{1};
    if (request == "fists left crate") return FistOrder{0, true};
    if (request == "fists right crate") return FistOrder{1, true};
    return {};
}

std::string FistReply(const FistReport& report) {
    Json reply;
    reply.Add("ok", true);
    if (report.reachable) reply.Add("reach", *report.reachable);
    const auto centimetres = [](std::optional<float> gap) {
        return gap && *gap >= 0 && *gap < 10 ? std::to_string(std::lround(*gap * 100)) : std::string("null");
    };
    if (report.gaps[0] || report.gaps[1]) reply.Raw("gaps", "[" + centimetres(report.gaps[0]) + ", " + centimetres(report.gaps[1]) + "]");
    const auto number = [](std::optional<unsigned> ms) { return ms && *ms < 1000 ? std::to_string(*ms) : std::string("null"); };
    if (report.meets[0] || report.meets[1]) reply.Raw("meets", "[" + number(report.meets[0]) + ", " + number(report.meets[1]) + "]");
    if (report.again) reply.Add("again", true);
    if (report.given) reply.Add("given", true);
    if (report.hurt) reply.Add("hurt", report.hurt);
    return reply.Add("fighting", report.fighting)
        .Raw("touches", "[" + std::to_string(report.touches[0]) + ", " + std::to_string(report.touches[1]) + "]")
        .Add("blows", report.blows)
        .Text();
}

FistReport ReadFists(std::string_view reply) {
    FistReport report;
    if (!reply.starts_with("{\"ok\": true")) return report;
    report.reachable = Flag(reply, "\"reach\": ");
    report.fighting = Flag(reply, "\"fighting\": ").value_or(false);
    report.again = Flag(reply, "\"again\": ").value_or(false);
    report.given = Flag(reply, "\"given\": ").value_or(false);
    const auto number = [&](std::string_view key, unsigned& to) {
        if (const auto at = reply.find(key); at != reply.npos) std::from_chars(reply.data() + at + key.size(), reply.data() + reply.size(), to);
    };
    number("\"hurt\": ", report.hurt);
    number("\"blows\": ", report.blows);
    const auto centimetres = Pair(reply, "\"gaps\": [");
    for (std::size_t side = 0; side < 2; ++side)
        if (centimetres[side]) report.gaps[side] = static_cast<float>(*centimetres[side]) / 100;
    report.meets = Pair(reply, "\"meets\": [");
    constexpr std::string_view key = "\"touches\": [";
    if (const auto at = reply.find(key); at != reply.npos) {
        const auto* end = reply.data() + reply.size();
        std::array<unsigned, 2> touches{};
        const auto left = std::from_chars(reply.data() + at + key.size(), end, touches[0]);
        if (left.ec == std::errc{} && end - left.ptr > 2 && left.ptr[0] == ',' && left.ptr[1] == ' ') {
            const auto right = std::from_chars(left.ptr + 2, end, touches[1]);
            if (right.ec == std::errc{} && right.ptr != end && *right.ptr == ']') report.touches = touches;
        }
    }
    return report;
}

bool InPunchingReach(Vec3 enemy, const std::array<std::optional<Vec3>, 2>& fists) {
    if (!(std::abs(enemy.z) <= 1.6f)) return false;
    for (const auto& fist : fists)
        if (fist && std::hypot(enemy.x - fist->x, enemy.y - fist->y) <= .9f) return true;
    const float away = std::hypot(enemy.x, enemy.y);
    // Two metres is the game's own limit for the first blow. Somebody pressed against the player has no direction.
    if (!(away <= 2.0f)) return false;
    return away <= .7f || enemy.y >= .26f * away;  // not beside or behind
}

std::optional<float> FistGap(Vec3 enemy, Vec3 fist) {
    const float gap = std::hypot(enemy.x - fist.x, enemy.y - fist.y);
    return std::abs(enemy.z) <= 1.6f && gap < 10 ? std::optional(gap) : std::nullopt;
}

std::optional<unsigned> MeetsIn(Vec3 to, Vec3 comes) {
    constexpr float kTouch = .40f;  // half a body, and most of the game's sphere
    constexpr float kPast = .90f;   // and the rest of the arm
    constexpr float kLeast = 1;     // metres a second: slower than this nobody runs at anybody
    const float away = std::hypot(to.x, to.y), pace = std::hypot(comes.x, comes.y);
    if (away <= kTouch) return 0;
    if (!std::isfinite(away) || !(pace >= kLeast)) return {};
    const float nearest = -(to.x * comes.x + to.y * comes.y) / pace;  // metres until he is nearest
    const float past = std::sqrt(std::max(0.f, away * away - nearest * nearest));
    if (nearest <= 0 || past > kPast) return {};
    const float seconds = (past < kTouch ? nearest - std::sqrt(kTouch * kTouch - past * past) : nearest) / pace;
    return seconds * 1000 <= kMeetsMs ? std::optional(static_cast<unsigned>(std::max(0.f, seconds * 1000))) : std::nullopt;
}

}  // namespace core
