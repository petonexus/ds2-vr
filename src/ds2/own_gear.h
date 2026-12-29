// The player's own backpack and its cargo, seen from his eyes. They belong behind him. When the trunk turns to throw, folds over an
// edge or leans on the board, a corner of them comes into the view from close by and covers it. What does that fades.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

#include "decima/near_camera.h"

namespace ds2 {

// Where the eyes are in the world, and which way the head looks.
struct HeadNow {
    std::array<double, 3> at{};
    core::Vec3 right, up, ahead;
};

struct GearSeen {
    float light = 1;     // the opacity that is left of it
    float inside = -90;  // how far the part that covers most is inside the edge of the view, in degrees
    float off = 9;       // and its distance from the eyes, in metres
};

inline GearSeen SeeGear(const decima::WornBox& worn, const HeadNow& head) noexcept {
    // The view of a headset ends 54 degrees to the side and 55 up and down. It starts to fade a little before it is seen.
    constexpr float kAside = 54, kHigh = 55, kFrom = -4, kAll = 8;  // degrees
    constexpr float kNear = .45f, kFar = .70f;                      // metres. Farther out hang the pouches on his legs.
    // What stands on his back up to there, metres under the eyes, is in the way of a look over the shoulder from farther off. In his
    // headset (23 December, 21:01 to 21:08) a box there covered the lower right of the view and was never within 70 cm of the eyes.
    constexpr float kBack = -.45f, kLegs = -.65f, kNearBack = 1.2f, kFarBack = 1.6f;
    constexpr int kSteps = 5;                                       // points along each side of the box
    const auto smooth = [](float part) { part = std::clamp(part, 0.f, 1.f); return part * part * (3 - 2 * part); };
    const auto eyes = worn.frame.Point(head.at);  // in the axes of the box, as all below
    const auto right = worn.frame.Direction(head.right), up = worn.frame.Direction(head.up), ahead = worn.frame.Direction(head.ahead);
    const auto rises = worn.frame.Direction(core::Vec3{0, 0, 1});
    const auto size = worn.high - worn.low;
    GearSeen seen;
    for (int i = 0; i < kSteps * kSteps * kSteps; ++i) {
        const auto along = [](int step) { return static_cast<float>(step % kSteps) / (kSteps - 1); };
        const auto at = worn.low + core::Vec3{size.x * along(i), size.y * along(i / kSteps), size.z * along(i / kSteps / kSteps)} - eyes;
        const float depth = core::Dot(at, ahead), off = core::Length(at);
        const float high = smooth((core::Dot(at, rises) - kLegs) / (kBack - kLegs));
        const float gone = std::lerp(kNear, kNearBack, high), whole = std::lerp(kFar, kFarBack, high);
        if (depth <= .01f || off >= whole) continue;
        const auto edge = [&](core::Vec3 axis, float last) {
            return last - std::atan(std::abs(core::Dot(at, axis)) / depth) * 180 / std::numbers::pi_v<float>;
        };
        const float inside = std::min(edge(right, kAside), edge(up, kHigh));
        const float light = 1 - smooth((inside - kFrom) / (kAll - kFrom)) * smooth((whole - off) / (whole - gone));
        if (light < seen.light || (seen.light == 1 && inside > seen.inside)) seen = {light, inside, off};
    }
    return seen;
}

// Whether he looks over his shoulder: how far the head is turned to either side of where his body faces, up or down as it may be.
class OverShoulder {
public:
    bool Follow(const HeadNow& head, const std::optional<decima::BodyFrame>& body) noexcept {
        // On the wall in his headset (23 December, 32:00 to 32:19) he had the rope before him within 35 degrees, and looked back at 75 to 112.
        constexpr float kFrom = 60, kUntil = 45;
        const float level = std::hypot(head.right.x, head.right.y), ahead = body ? std::hypot(body->forward.x, body->forward.y) : 0;
        aside_ = 0;
        if (!(level > .1f && ahead > .1f)) return on_ = false;
        const float cosine = (head.right.x * body->forward.y - head.right.y * body->forward.x) / (level * ahead);
        aside_ = std::acos(std::clamp(cosine, -1.f, 1.f)) * 180 / std::numbers::pi_v<float>;
        return on_ = aside_ > (on_ ? kUntil : kFrom);
    }
    float aside() const noexcept { return aside_; }  // degrees

private:
    bool on_ = false;
    float aside_ = 0;
};

// How far a point of the world is from a box, in metres; 0 inside it.
inline float FromBox(const decima::WornBox& box, const std::array<double, 3>& world) noexcept {
    const auto at = box.frame.Point(world);
    const auto out = [](float now, float low, float high) { return std::max({low - now, now - high, 0.f}); };
    return core::Length({out(at.x, box.low.x, box.high.x), out(at.y, box.low.y, box.high.y), out(at.z, box.low.z, box.high.z)});
}

// What he does at this moment that lets the view alone decide about a piece he wears.
struct WornLook {
    bool rides = false;          // the board
    bool over_shoulder = false;
    std::array<float, 2> hands{9, 9};  // metres from the piece to each tracked hand, left and right
    bool only_hands = false;     // nothing but his hands is drawn: a look back on the rope, a landing, a climb
    float looks = 0;             // how far he looks at what that arm carries (ArmLook), up to 1
};

// How many degrees the middle of a box is from the middle of his view.
inline float FromLook(const decima::WornBox& box, const HeadNow& head) noexcept {
    const auto eyes = box.frame.Point(head.at), ahead = box.frame.Direction(head.ahead);
    const auto at = (box.low + box.high) * .5f - eyes;
    const float off = core::Length(at);
    return off > .01f ? std::acos(std::clamp(core::Dot(at, ahead) / off, -1.f, 1.f)) * 180 / std::numbers::pi_v<float> : 0;
}

// Whether he looks at what one of his arms carries, or has it before his eyes by accident. On his board (23 December, 2:57 to 9:30)
// the racks covered the view 120 times, and never closer than 34 degrees to its middle: he leaned and looked into a bend. So he has
// to turn the middle of his view to it, and stay a moment. Both limits and both times differ, and it cannot flicker between them.
class ArmLook {
public:
    // `aside` as FromLook has it, the least of the arm's pieces, or nothing while the game has not asked about them again.
    float Follow(std::optional<float> aside, std::uint64_t now) noexcept {
        constexpr float kAt = 25, kAway = 35, kComesMs = 200;
        constexpr std::uint64_t kLooksMs = 300, kLeavesMs = 500, kForgetMs = 1000;
        if (aside) asked_ = now;
        else if (now - asked_ > kForgetMs) aside = 180.f;
        if (!aside) return light_;
        if (looks_ ? *aside < kAway : *aside > kAt) since_ = now;
        else if (now - since_ >= (looks_ ? kLeavesMs : kLooksMs)) looks_ = !looks_, since_ = now;
        const float step = static_cast<float>(std::min<std::uint64_t>(now - last_, 100)) / kComesMs;
        last_ = now;
        return light_ = std::clamp(light_ + (looks_ ? step : -step), 0.f, 1.f);
    }

private:
    std::uint64_t asked_ = 0, since_ = 0, last_ = 0;
    bool looks_ = false;
    float light_ = 0;
};

// The pieces that his hands, arms and waist hold, or held a moment ago. He put them there to look at, and may do so from close by.
// The game takes a thrown piece out of the hand one update before it leaves the body. A fade in that update goes with the piece
// through the air, because its opacity comes back only bit by bit.
class HeldPieces {
public:
    // Before the slots are read again. A piece on an arm was in its slot at this reading or, while that goes on, at the one before.
    void Reads(std::uint64_t now) noexcept { before_ = last_.exchange(now); }
    static constexpr int kWaist = 2;
    void Holds(const void* piece, std::uint64_t now, int arm = -1) noexcept {  // 0 on his left arm, 1 on his right, or kWaist
        auto place = std::ranges::find_if(held_, [&](const Hand& hand) { return hand.piece == piece; });
        if (place == held_.end()) place = std::ranges::min_element(held_, {}, [](const Hand& hand) { return hand.at.load(); });
        place->piece = piece;
        place->arm = arm;
        place->at = now;
    }
    // The least opacity of that piece now: 1 in the hand and for a second after it, then less until the view alone decides again.
    // Riding the board the view alone decides: a rack on his left shoulder covered most of it as he looked into a bend. What he looks
    // at there on purpose is whole. While only his hands are drawn, no arm carries anything: on the rope both hands hold it, and
    // the other one was 36 to 43 cm from the rack on his left, which stayed half there (23 December, 35:31 to 35:45).
    // So it does about a rack on an arm in a look over the shoulder, unless the other hand is there to take it: he looks at what he
    // takes. The hand of that arm hangs beside its rack all the time.
    // What hangs at his waist goes while only his hands are drawn, or it floats there alone (S060 / 001, 210114 / 001).
    float Least(const void* piece, std::uint64_t now, const WornLook& look = {}) const noexcept {
        constexpr float kWholeMs = 1000, kGoesMs = 400;
        constexpr float kThere = .35f, kAway = .45f;  // metres
        const auto held = std::ranges::find_if(held_, [&](const Hand& hand) { return hand.piece == piece; });
        if (!piece || held == held_.end()) return 0;
        const bool worn = held->arm >= 0 && held->at >= before_;
        if (look.rides) return worn && !look.only_hands ? look.looks : 0;
        if (look.only_hands && worn) return 0;
        const auto gone = static_cast<float>(now - std::min(now, held->at.load()));
        if (const int arm = held->arm; look.over_shoulder && worn && arm != kWaist)
            return std::clamp((kAway - look.hands[1 - arm]) / (kAway - kThere), 0.f, 1.f);
        return std::clamp(1 - (gone - kWholeMs) / kGoesMs, 0.f, 1.f);
    }

    int Place(const void* piece) const noexcept {  // where on his body it hangs now, as Holds has it, or -1
        const auto held = std::ranges::find_if(held_, [&](const Hand& hand) { return hand.piece == piece; });
        return held == held_.end() || held->at < before_ ? -1 : held->arm.load();
    }
    int Arm(const void* piece) const noexcept {  // that carries it now, or -1
        const int place = Place(piece);
        return place == kWaist ? -1 : place;
    }

private:
    struct Hand {  // the game asks for several pieces at once, on its workers
        std::atomic<const void*> piece = nullptr;
        std::atomic<int> arm = -1;
        std::atomic<std::uint64_t> at = 0;
    };
    std::array<Hand, 24> held_;
    std::atomic<std::uint64_t> last_ = 0, before_ = 0;
};

}  // namespace ds2
