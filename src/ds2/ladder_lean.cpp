#include "ds2/ladder_lean.h"

#include <algorithm>
#include <cmath>

#include "ds2/arm_torso.h"

namespace ds2 {

using core::Vec3;

std::optional<Rungs> RungsBefore(const decima::LadderPlace& ladder, const decima::BodyFrame& body) noexcept {
    constexpr float kFlat = .87f;     // 30 degrees from the ground
    constexpr float kUnder = -.05f;   // nobody was ever seen on the lower side
    constexpr float kFacing = -.35f;  // of the way ahead that goes into the ladder. The body turns round to it when it gets on at the top
    // The game itself keeps the climber off the ladder along this axis (0xFCA440).
    const auto normal = body.Direction(ladder.frame.forward);
    const float level = std::hypot(normal.x, normal.y);
    if (!(normal.z < kFlat && normal.z > kUnder && normal.y < kFacing * level)) return {};
    return Rungs{normal, body.Direction(ladder.frame.up), -core::Dot(body.Point(ladder.frame.position), normal)};
}

float EyesOffRungs(Vec3 normal) noexcept {
    // An arm of its own length reaches 55 to 60 cm, so from here it has the bars from the belly up to just under the eyes, and is
    // not drawn out to them.
    constexpr float kShoulders = .34f;
    constexpr float kFace = .34f;  // on an upright ladder the shoulders would bring the eyes nearer than this
    return std::max(kFace, kShoulders + kShouldersUnderEyes * normal.z - kNeckBehindEyes * std::hypot(normal.x, normal.y));
}

Vec3 ToTheClimb(const decima::LadderPlace& ladder, const decima::BodyFrame& body, const std::array<double, 3>& eyes) noexcept {
    constexpr float kMost = .8f;  // metres: 25 degrees to one side
    const auto& rungs = ladder.frame.right;
    const Vec3 aside{rungs.x, rungs.y, 0};
    const float level = core::Dot(aside, aside);
    if (!(level > .5f)) return {};
    const Vec3 over{static_cast<float>(eyes[0] - body.position[0]), static_cast<float>(eyes[1] - body.position[1]),
                    static_cast<float>(eyes[2] - body.position[2])};
    const auto way = aside * (-core::Dot(over, rungs) / level);
    const float length = core::Length(way);
    return length > kMost ? way * (kMost / length) : way;
}

Vec3 OffTheRungs(const Rungs& rungs, Vec3 shoulders, Vec3 hips) noexcept {
    constexpr float kClear = .30f;  // half a body, and the knees that bend before it
    if (!(rungs.Off(hips) < kClear)) return hips;
    const auto trunk = hips - shoulders;
    const float length = core::Length(trunk);
    if (!(length > .1f)) return hips;
    const float back = std::clamp(kClear - rungs.Off(shoulders), -length, length);
    const auto aside = trunk - rungs.normal * core::Dot(trunk, rungs.normal) - rungs.up * core::Dot(trunk, rungs.up);
    const float down = std::sqrt(std::max(length * length - back * back - core::Dot(aside, aside), 0.f));
    // Under a head far back from the ladder the trunk lies across to it, and has no lower end to lean on.
    const float hangs = std::clamp(-core::Dot(trunk, rungs.up) / (.4f * length), 0.f, 1.f);
    const auto leaned = shoulders + rungs.normal * back + aside - rungs.up * down;
    return hips + (leaned - hips) * (hangs * hangs * (3 - 2 * hangs));
}

void LadderEyes::Leap(const std::array<double, 3>& to, double now, bool seen) noexcept {
    constexpr double kGap = .25, kAfter = .5;  // seconds: of a frame that ends all this, and that a leap may come after the ladder
    constexpr float kHurry = 3, kElsewhere = 2;  // metres a second, and metres
    constexpr float kPace = 10;                  // a second. It starts softly and has nine tenths of the way after 0.4 s
    const double seconds = now - frame_;
    const core::Vec3 step{static_cast<float>(to[0] - last_[0]), static_cast<float>(to[1] - last_[1]), static_cast<float>(to[2] - last_[2])};
    const float length = core::Length(step), most = kHurry * static_cast<float>(seconds);
    last_ = to;
    frame_ = now;
    if (!seen || !(seconds >= 0 && seconds < kGap) || !(length < kElsewhere)) {
        behind_ = catching_ = {};
        return;
    }
    const float t = static_cast<float>(seconds), left = std::exp(-kPace * t);
    const auto pull = catching_ + behind_ * kPace;
    behind_ = (behind_ + pull * t) * left;
    catching_ = (catching_ - pull * (kPace * t)) * left;
    if (now - climbed_ <= kAfter && length > most) behind_ = behind_ - step * (1 - most / length);
}

decima::ViewFrustum LadderEyes::Follow(decima::ViewFrustum view, const std::optional<decima::LadderPlace>& ladder,
                                       const std::optional<decima::BodyFrame>& body, double now, bool seen) noexcept {
    constexpr double kSeconds = .8;
    if (ladder) climbed_ = now;
    Leap(view.position, now, seen);
    const auto rungs = ladder && body ? RungsBefore(*ladder, *body) : std::nullopt;
    if (rungs) {
        const auto aside = ToTheClimb(*ladder, *body, view.position);
        const float off = rungs->Off(body->Point(view.position)) + core::Dot(aside, ladder->frame.forward);
        by_ = aside + ladder->frame.forward * (EyesOffRungs(rungs->normal) - off);
    }
    if (seen) {
        const double step = at_ < 0 ? 1 : std::max(0.0, now - at_) / kSeconds;
        at_ = now;
        part_ = rungs ? std::min(1.0, part_ + step) : std::max(0.0, part_ - step);
    }
    const double eased = part_ * part_ * (3 - 2 * part_);
    view.position[0] += by_.x * eased + behind_.x;
    view.position[1] += by_.y * eased + behind_.y;
    view.position[2] += by_.z * eased + behind_.z;
    return view;
}

}  // namespace ds2
