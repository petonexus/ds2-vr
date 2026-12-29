#include "xr/strike_notes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xr {
namespace {

constexpr float kRests = 1.2f, kFast = 3, kLost = 20;  // metres a second
constexpr float kFar = .25f, kOut = .15f;              // metres: of the way, and away from the head for a fist
constexpr float kFistNear = 1.2f, kCrateNear = 5;      // metres from the hand to the nearest enemy
constexpr std::uint64_t kSoonMs = 500, kAnswerMs = 400;
constexpr unsigned kMost = 200;  // lines in one session

float Level(core::Vec3 v) { return std::hypot(v.x, v.z); }

}  // namespace

std::optional<std::string> StrikeNotes::Track(std::size_t side, std::uint64_t now, const Hand& hand, const Enemies& enemies) {
    auto& own = sides_[side];
    for (auto* stroke : {&own.goes, &own.over})
        if (*stroke) (*stroke)->begun |= hand.begun;
    // A hand that only closes beside a loose piece counts as one with cargo as well. Between blows the game may have no piece ready.
    if (hand.ready) own.ready_at = now;
    const bool crate = hand.crate && own.ready_at && now - own.ready_at < 1500;
    const bool seen = hand.from_eyes && std::isfinite(core::Length(*hand.from_eyes));
    float speed = 0, step = 0;
    if (!seen || (own.last && (now < own.time || now - own.time > 70))) {
        own.goes.reset();
        own.last.reset();
    } else if (own.last) {
        if (now - own.time < 4) return {};
        step = core::Length(*hand.from_eyes - *own.last);
        speed = 1000 * step / static_cast<float>(now - own.time);
        if (speed > kLost) own.goes.reset(), speed = 0;
    }
    if (hand.closed && speed >= kRests) {
        if (!own.goes) own.goes = Stroke{.start = *own.last, .crate = crate};
        auto& goes = *own.goes;
        goes.way += step;
        goes.fastest = std::max(goes.fastest, speed);
        goes.out = std::max(goes.out, Level(*hand.from_eyes) - Level(goes.start));
        goes.crate |= crate;
        goes.asked |= hand.asked;
        goes.soon |= own.asked_at && now - own.asked_at < kSoonMs;
        if (hand.hindered) goes.hindered = hand.hindered;
    } else if (own.goes) {
        own.goes->opened = !hand.closed;
        own.goes->ended = now;
        own.over = std::exchange(own.goes, std::nullopt);
    }
    if (hand.asked) own.asked_at = now;
    if (seen) own.last = hand.from_eyes, own.time = now;
    // Whether the game has begun a blow shows some frames after it was asked.
    if (!own.over || (own.over->crate && own.over->asked && !own.over->begun && now - own.over->ended < kAnswerMs)) return {};
    const auto over = *std::exchange(own.over, std::nullopt);
    if (said_ >= kMost || over.fastest < kFast || over.way < kFar) return {};
    if (!over.crate && (over.asked || over.out < kOut)) return {};  // a punch has its line, and a fist also comes home
    return Say(side, over, enemies());
}

std::optional<std::string> StrikeNotes::Say(std::size_t side, const Stroke& stroke, const core::FistReport& enemies) {
    const auto& gap = enemies.gaps[side];
    if (!gap || *gap > (stroke.crate ? kCrateNear : kFistNear)) return {};
    const char* why = stroke.hindered ? stroke.hindered : stroke.soon ? "too soon after the last one" : "not the way of a punch";
    if (stroke.crate)
        why = stroke.begun ? "the game strikes with it" : stroke.asked ? "asked for, and the game began no blow" : stroke.hindered ? stroke.hindered :
              enemies.reachable != true ? "nobody in reach" : stroke.opened ? "let go before it was a blow" : "too short or too slow for a blow";
    ++said_;
    char text[200];
    std::snprintf(text, sizeof text, "the %s hand %s %.0f cm at %.1f m/s, the nearest enemy %.1f m from it: %s", side ? "right" : "left",
                  stroke.crate ? "swung a crate" : "went out as a fist", 100 * stroke.way, stroke.fastest, *gap, why);
    return text;
}

}  // namespace xr
