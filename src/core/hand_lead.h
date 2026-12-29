// How far a hand will have gone when a picture is seen. The headset turns each picture to the newest look, but it knows nothing of the
// hands in it: they stay where they were when the game was told of them, some 76 ms before in the mod's own frames.
#pragma once

#include "core/pose.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace core {

// How much of its lead a hand keeps, 0 to 1, by where it is from the eyes. Against the chest a glove that is 3 cm ahead is in the coat or
// past the strap, and a hand that reaches for its own body does not look at a far thing. In front of the arms or out to a side it is whole.
inline float LeadShare(const Pose& eyes, Vec3 hand) {
    constexpr float kChest = .12f, kClear = .24f, kShoulder = .30f, kAside = .42f;  // metres ahead of the eyes, and to a side
    auto forward = Rotate(eyes.orientation, {0, 0, -1});
    forward.y = 0;
    const float level = Length(forward);
    if (!(level >= .3f)) return 1;  // who looks straight up or down has no ahead to measure from
    forward = forward * (1.f / level);
    const auto offset = hand - eyes.position;
    const auto part = [](float at, float none, float all) { return std::clamp((at - none) / (all - none), 0.f, 1.f); };
    return std::max(part(Dot(offset, forward), kChest, kClear), part(std::abs(Dot(offset, Cross(forward, {0, 1, 0}))), kShoulder, kAside));
}

class HandLead {
public:
    // Once for each refresh, with the time that the hand was asked for. Nothing: it is not tracked now. `age`: how old a picture is when it
    // is seen, in seconds, 0 where nobody measures it. A hand that has no `share` of it, as it aims or holds something, goes back to its own place.
    void Follow(double seconds, std::uint64_t epoch, const std::optional<Vec3>& hand, float age, float share) {
        const auto& last = seen_[(count_ + kSeen - 1) % kSeen];
        const auto passed = static_cast<float>(seconds - last.seconds);
        if (count_ && (!hand || epoch != epoch_ || !(passed > 0) || passed > kPause || Length(*hand - last.hand) > kJump * passed)) count_ = 0;
        epoch_ = epoch;
        if (!hand || !count_) ahead_ = {};
        if (!hand) return;
        seen_[count_++ % kSeen] = {seconds, *hand};
        if (count_ < kSeen) return;
        const auto way = (share > 0 ? Farther(age) * share : Vec3{}) - ahead_;
        const float length = Length(way), most = (Dot(way, ahead_) < 0 ? kLetsGo : kGrows) * passed;
        ahead_ = length > most ? ahead_ + way * (most / length) : ahead_ + way;
    }

    Vec3 ahead() const { return ahead_; }

private:
    // The hands are very good as they are, so this has to be careful: 3 cm at most, coming slowly, and gone when the hand stops. In 327 stops of
    // three sessions it went no more than 1 mm past the hand itself in nine of ten.
    static constexpr std::size_t kSeen = 5;
    static constexpr float kPart = .5f, kMost = .03f;     // of the age, metres
    static constexpr float kBrakes = 12;                  // metres a second, a second: an arm that stops at once. It brakes with less as a rule
    static constexpr float kWary = 2.5f;                  // how much harder than it is seen to a hand is taken to brake
    static constexpr float kNoise = .1f;                  // metres a second: a slowing that tracking makes by itself
    static constexpr float kGrows = .2f, kLetsGo = .9f;   // metres a second
    static constexpr float kPause = .05f;                 // seconds: more than a refresh that was missed
    static constexpr float kJump = 9;                     // metres a second: tracking that finds the hand elsewhere, not an arm

    // No farther than the way in which the hand can stop, by its speed over the last 44 ms. That follows from the speed alone, so the lead
    // rests while the hand goes on evenly; one that foresaw every slowing went to and fro seven times a second. The turn of the hand is left
    // alone: carried on, it took 6 mm off the 30 at the tip of a gun and doubled its jerks.
    Vec3 Farther(float age) const {
        const auto &first = seen_[count_ % kSeen], &middle = seen_[(count_ + kSeen / 2) % kSeen], &now = seen_[(count_ + kSeen - 1) % kSeen];
        const auto way = now.hand - first.hand;
        const float length = Length(way);
        if (length == 0) return {};
        const auto speed = [&](const Seen& from, const Seen& to) { return Dot(to.hand - from.hand, way) / length / static_cast<float>(to.seconds - from.seconds); };
        const float before = speed(first, middle), after = speed(middle, now), half = static_cast<float>(now.seconds - first.seconds) / 2;
        const float harder = std::max((before - after) / half * kWary - kBrakes, 0.f);
        const float pace = std::clamp(after - harder * half / 2 + kNoise, 0.f, length / (2 * half));
        return way * (std::min({pace * pace / (2 * (kBrakes + harder)), pace * std::max(age, 0.f) * kPart, kMost}) / length);
    }

    struct Seen {
        double seconds;
        Vec3 hand;
    };
    std::array<Seen, kSeen> seen_{};
    std::size_t count_ = 0;
    std::uint64_t epoch_ = 0;
    Vec3 ahead_{};
};

}  // namespace core
