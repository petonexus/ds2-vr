#include "core/cargo_place.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/arm_ik.h"
#include "core/cargo_hold.h"

namespace core {
namespace {

// Metres from the bones to the clothes, and from there to the piece.
constexpr float kArmThick = .055f, kTouches = .05f, kLeaves = .09f;

// From the clothes of a limb to the piece, and which point of the bone that is.
float Gap(const CargoBox& piece, const LimbNow& limb) {
    constexpr int kSteps = 6;
    float least = INFINITY;
    for (int i = 0; i <= kSteps; ++i) {
        // Not at the joints: the piece hangs from the middle of the limb.
        const float part = .15f + .6f * static_cast<float>(i) / kSteps;
        least = std::min(least, CargoGap(limb.from + (limb.to - limb.from) * part, piece) - kArmThick);
    }
    return least;
}

}  // namespace

std::optional<Pose> BetweenHands(const Pose& held, Vec3 first, Vec3 own, Vec3 second) {
    const auto from = Placed(held, {{}, own}).position - first, to = second - first;
    const float wide = Length(from), apart = Length(to);
    if (!std::isfinite(wide + apart) || std::abs(apart - wide) > kHandsPart) return {};
    constexpr float kNoLine = .06f;  // two hands at one place give the piece no direction
    if (wide < kNoLine || apart < kNoLine) return held;
    if (Dot(from, to) < 0) return {};
    const auto turn = RotationBetween(from, to);
    return Pose{Multiply(turn, held.orientation), first + Rotate(turn, held.position - first) + to * ((apart - wide) / (2 * apart))};
}

Vec3 SlidesTo(const CargoBox& alone, Vec3 first, Vec3 own, Vec3 second) {
    const Pose held{FromAxes(alone.right, alone.forward, alone.up), alone.at};
    const auto from = Placed(held, {{}, own}).position - first, to = second - first;
    const float excess = std::abs(Length(to) - Length(from));
    if (!(excess > kHandsGive) || Dot(from, to) <= 0) return own;
    // The palm as it is to the piece once that has turned after the two hands.
    const auto turned = first + Rotate(Conjugate(RotationBetween(from, to)), to);
    const auto there = Placed(Inverse(held), {{}, NearestOn(turned, alone)}).position;
    return own + (there - own) * (1 - kHandsGive / excess);
}

std::optional<Limb> LimbUnder(const CargoBox& piece, const Limbs& limbs, int hand, std::optional<Limb> was) {
    std::optional<Limb> best;
    float least = INFINITY;
    const auto middle = piece.at + piece.right * ((piece.low.x + piece.high.x) / 2) + piece.forward * ((piece.low.y + piece.high.y) / 2) +
                        piece.up * ((piece.low.z + piece.high.z) / 2);
    for (std::size_t i = 0; i < limbs.size(); ++i) {
        const auto limb = static_cast<Limb>(i);
        const auto& now = limbs[i];
        if (!now || static_cast<int>(i) == hand || !(Length(now->to - now->from) > .05f)) continue;
        if (!(Dot(middle - now->from, now->outward) > kArmThick / 2)) continue;
        const float gap = Gap(piece, *now);
        if (gap <= (was == limb ? kLeaves : kTouches) && gap < least) least = gap, best = limb;
    }
    return best;
}

std::optional<float> ReachesWorn(Vec3 palm, std::optional<Vec3> glove, const CargoBox& piece, bool on_arm) {
    const float gap = std::min(CargoGap(palm, piece), glove ? CargoGap(*glove, piece) : INFINITY);
    return gap <= (on_arm ? kWornReach : kWaistReach) ? std::optional(gap) : std::nullopt;
}

std::optional<Limb> LimbRest::Feel(std::uint64_t now, std::optional<Limb> touched, Vec3 palm) {
    const float seconds = static_cast<float>(now - std::min(now, last_)) / 1000;
    const bool moved = last_ && Length(palm - palm_) > kStill * seconds + .002f;  // two millimetres of tracking noise
    if (!touched || touched != touched_ || moved || !last_ || seconds > .25f) since_ = now;
    touched_ = touched;
    palm_ = palm;
    last_ = now;
    return touched_ && now - since_ >= kRestMs ? touched_ : std::nullopt;
}

HandCurl CurlOnto(const PalmNow& hand, const CargoBox& box) {
    constexpr float kRadius = .008f, kDegree = std::numbers::pi_v<float> / 180;
    constexpr int kSteps = 20;
    // Where a finger leaves the hand, from the middle of the palm: along the fingers, towards the thumb, and out of the palm.
    // The palm is 3 cm off the bones, which end in the knuckles a centimetre past it. Then its three bones, and how far each
    // joint bends open and closed: decima::FingersAt, with the first joint measured against the back of the hand.
    struct Finger {
        Vec3 root;
        std::array<float, 3> bones, open, closed;
    };
    // How deep a point is in the box, or in the skin of the finger before it.
    const auto deep = [&](Vec3 point) {
        const float gap = CargoGap(point, box);
        if (gap > 0) return std::max(0.f, kRadius - gap);
        const auto from = point - box.at;
        const Vec3 own{Dot(from, box.right), Dot(from, box.forward), Dot(from, box.up)};
        const auto in = [](float at, float low, float high) { return std::min(at - low, high - at); };
        return kRadius + std::min({in(own.x, box.low.x, box.high.x), in(own.y, box.low.y, box.high.y), in(own.z, box.low.z, box.high.z)});
    };
    const auto depth = [&](const Finger& finger, float curl) {
        auto at = hand.at + hand.fingers * finger.root.x + hand.thumb * finger.root.y + hand.facing * finger.root.z;
        float bend = 0, most = 0;
        for (std::size_t bone = 0; bone < finger.bones.size(); ++bone) {
            bend += std::lerp(finger.open[bone], finger.closed[bone], curl) * kDegree;
            const auto way = hand.fingers * std::cos(bend) + hand.facing * std::sin(bend);
            for (const float part : {.5f, 1.f}) most = std::max(most, deep(at + way * (finger.bones[bone] * part)));
            at = at + way * finger.bones[bone];
        }
        return most;
    };
    const auto closes = [&](float across) {
        const Finger finger{{.012f, across, -.03f}, {.045f, .028f, .022f}, {10, 20, 11}, {65, 97, 57}};
        const auto at = [](int step) { return static_cast<float>(step) / kSteps; };
        int step = 0, best = 0;
        for (float least = INFINITY; step <= kSteps; ++step) {
            const float now = depth(finger, at(step));
            if (now <= 0) break;
            if (now < least - .001f) least = now, best = step;
        }
        if (step > kSteps) return at(best);  // no way out
        if (step) return at(step);           // it lies on the other side of what it was in
        while (step < kSteps && depth(finger, at(step + 1)) <= 0) ++step;
        return at(step);
    };
    const float middle = closes(.005f), ring = closes(-.015f), little = closes(-.035f);
    // The thumb goes round the other side of what the fingers hold, and not across a flat face.
    return {closes(.027f), middle, .8f * std::min({middle, ring, little}), ring - middle, little - middle};
}

}  // namespace core
