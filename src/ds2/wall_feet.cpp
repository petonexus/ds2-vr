#include "ds2/wall_feet.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/hand_curl.h"

namespace ds2 {
namespace {

using core::Vec3;

constexpr float kDegree = .0174532925f;
constexpr float kKnee = .10f;    // from the middle of a knee to the rock, at least
constexpr float kBall = .03f;    // from the ball of a foot to what it stands on
constexpr float kAnkle = .09f;   // and from the ankle, when the whole sole does
constexpr float kCap = .035f;    // how much the end of the boot, ahead of the ball, needs more than that on the tips of the toes
constexpr Vec3 kToBall{0, .13f, -.07f};  // from the ankle, for a skeleton that does not name its toes

float Smooth(float x) noexcept {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3 - 2 * x);
}

Vec3 Unit(Vec3 v) noexcept { return v * (1 / std::max(core::Length(v), 1.e-4f)); }

constexpr float kWalks = 35, kClimbs = 50;  // degrees: up to the first a person walks, and from the second on it is a climb

// With the wall ahead.
float Climbs(Vec3 normal, float level) noexcept {
    return Smooth((Steepness(normal) - kWalks) / (kClimbs - kWalks)) * Smooth((-normal.y / level - .35f) / .35f);
}

// How much shorter than its bones the animation holds a leg: more in the one that swings than in the one that stands.
float Folded(const std::array<Vec3, 3>& leg) noexcept {
    return 1 - core::Length(leg[2] - leg[0]) / std::max(core::Length(leg[1] - leg[0]) + core::Length(leg[2] - leg[1]), .1f);
}

struct Knee {
    Vec3 way, at;
};
// Up the wall, and out to its own side as far as it takes to stay clear of the rock.
Knee KneeOn(Vec3 normal, Vec3 up, Vec3 out, Vec3 hip, float hip_from_wall, Vec3 ankle, float thigh, float shin) noexcept {
    const float span = std::clamp(core::Length(ankle - hip), .05f, (thigh + shin) * .998f);
    const auto line = Unit(ankle - hip);
    const float along = (thigh * thigh - shin * shin + span * span) / (2 * span);
    const float high = std::sqrt(std::max(thigh * thigh - along * along, 0.f));
    auto rise = up - normal * .05f;
    rise = Unit(rise - line * core::Dot(rise, line));
    auto aside = out - line * core::Dot(out, line);
    aside = Unit(aside - rise * core::Dot(aside, rise));
    const float room = hip_from_wall + core::Dot(line, normal) * along - kKnee, into = -core::Dot(rise, normal) * high;
    // Knees point a little outward in any climb, 20 degrees here, and at most 70.
    const float straight = std::clamp(room / std::max(into, .001f), .35f, .94f);
    const auto way = rise * straight + aside * std::sqrt(1 - straight * straight);
    return {way, hip + line * along + way * high};
}

}  // namespace

float Steepness(Vec3 normal) noexcept { return std::atan2(std::hypot(normal.x, normal.y), normal.z) / kDegree; }

std::optional<Wall> WallFeet::Follow(const decima::RopeFaces& seen, const decima::BodyFrame& body, bool walks, std::uint64_t now) noexcept {
    constexpr float kSureMs = 200, kStandsMs = 300, kPastMs = 100, kComesMs = 150, kRockMs = 500;
    constexpr float kStands = .2f, kHolds = 1.6f, kBehind = -.05f, kCapsule = .38f, kLessSteep = 25;
    const auto went = [&] {
        const auto& [x, y, z] = stood_;
        return Vec3{static_cast<float>(body.position[0] - x), static_cast<float>(body.position[1] - y), static_cast<float>(body.position[2] - z)};
    };
    if (now - at_ > 1000 || core::Length(went()) > 1) *this = {};
    if (known_) root_ += core::Dot(went(), normal_);  // the rock stays where it is while he goes
    stood_ = body.position;
    const float elapsed = static_cast<float>(std::min<std::uint64_t>(now - std::exchange(at_, now), 100));
    // Out of the rock, from the plane of a face to where the body stands. Less than nothing for the edge above him, or once past it.
    const auto before = [&](const decima::RopeFace& face, Vec3 normal) { return -core::Dot(body.Point(face.point), body.Direction(normal)); };
    if (seen.wall && Steepness(seen.wall->normal) > kWalks && before(*seen.wall, seen.wall->normal) > kBehind) {
        face_ = seen.wall;
    } else if (face_ && (!climbs_ || core::Length(body.Point(face_->point)) > kHolds || !(before(*face_, face_->normal) > kBehind))) {
        face_.reset();
    }
    if (!walks) face_.reset(), sure_ = 0;
    // At the foot of a wall he can stand on ground that is steeper than he would walk on, but much less steep than that wall.
    const float under = seen.ground && core::Length(body.Point(seen.ground->point)) < kStands ? Steepness(seen.ground->normal) : 90;
    const bool stands = under < kWalks || (face_ && under < kClimbs && under < Steepness(face_->normal) - kLessSteep);
    sure_ = face_ && !stands ? std::min(1.f, sure_ + elapsed / kSureMs) : std::max(0.f, sure_ - elapsed / (face_ ? kStandsMs : kPastMs));
    if (sure_ >= 1) climbs_ = true;
    if (sure_ <= 0) climbs_ = false;
    if (face_) {
        const float step = known_ && part_ > 0 ? core::Eased(0, 1, elapsed, kRockMs) : 1.f;
        const auto normal = normal_ + (face_->normal - normal_) * step;
        if (core::Length(normal) > .1f) normal_ = Unit(normal);
        // The point can be of another bump than the normal. The body is no deeper in the rock than its capsule lets it.
        root_ += (std::max(before(*face_, normal_), kCapsule * (1 - normal_.z) + kBehind) - root_) * step;
        known_ = true;
    }
    part_ = core::Eased(part_, climbs_ ? 1.f : 0.f, elapsed, kComesMs);
    if (!climbs_ && part_ < .01f) part_ = 0;
    if (!face_ && idle()) known_ = false;
    last_ = known_ && part_ > 0 ? std::optional(Wall{body.Direction(normal_), root_, part_}) : std::nullopt;
    return last_;
}

std::optional<WallStep> StepOnWall(const Wall& wall, const decima::ArmPoseSample::Legs& native, Vec3 rest, Vec3 move, std::size_t side,
                                   float thigh, float shin) noexcept {
    const auto normal = wall.normal;
    const float level = std::hypot(normal.x, normal.y), length = thigh + shin;
    if (side > 1 || !(level > .1f) || !(length > .1f)) return {};
    // He climbs the way he faces. On rock that is turned to him the straight way up it would cross the legs and tip the boots.
    const auto up = Unit(Vec3{0, normal.z, -normal.y}), across = core::Cross(up, normal);
    const auto hips = (native.joints[0][0] + native.joints[1][0]) * .5f, middle = hips + rest;
    const float away = core::Dot(middle, normal) + wall.root;
    const float gap = away - .15f;  // for the ankles, which stay off the rock by about a foot's length
    const float part = wall.part * Climbs(normal, level) * Smooth(away / .2f) * (1 - Smooth((gap / length - .75f) / .2f));
    if (!(part > 0)) return {};

    // The steps of the animation, taken along a line 30 degrees up, between a level floor and the steepest slope that it is made
    // for. A planted foot goes back as fast as the body goes on, give or take 7%, so it stays about on its spot.
    constexpr float kLongest = .30f, kBent = .76f, kStretched = .95f, kSoft = .03f;
    const auto from_hips = native.joints[side][2] - hips;
    const float step = std::clamp(from_hips.y * .93f + (native.joints[side][2].z - kAnkle) * .54f, -kLongest, kLongest);
    // Softly, for hips that are just too far from the rock: the plain root would let a boot dart as the slope changes by a degree.
    const auto below = [&](float share) {
        return std::sqrt(kSoft * std::log1p(std::exp(std::min((share * share * length * length - gap * gap) / kSoft, 60.f))));
    };
    const float down = std::min(below(kBent) - step, below(kStretched));
    const float off = std::clamp((Folded(native.joints[side]) - Folded(native.joints[1 - side])) * .5f, 0.f, .05f);
    const auto spot = middle - normal * (away - off) - up * (down - kAnkle) + across * from_hips.x;  // of the ball of the foot

    // The whole sole goes on the rock if the ankle bends that far, and otherwise the ball of the foot with the heel off it. That
    // moves the ankle, which moves the knee, which bends the ankle: four passes settle it.
    constexpr float kAnkleBends = 40 * kDegree, kHeelOff = 80 * kDegree, kReach = .985f;
    const auto to_ball = native.toes[side] ? *native.toes[side] - native.joints[side][2] : kToBall;
    const float foot = std::sqrt(std::max(to_ball.y * to_ball.y + to_ball.z * to_ball.z, .0025f));
    const float under = std::asin(std::min((kAnkle - kBall) / foot, .7f));  // the ball is lower than the ankle on a flat foot
    const auto hip = native.joints[side][0] + move;
    const float hip_from_wall = core::Dot(hip, normal) + wall.root;
    const auto out = across * (side ? 1.f : -1.f);
    float heel = 50 * kDegree;
    const auto toward_toes = [&] { return (up * std::cos(heel + under) - normal * std::sin(heel + under)) * foot; };
    const auto ankle = [&] {
        const auto at = spot + normal * (kBall + kCap * std::sin(heel)) - toward_toes(), from = at - hip;
        // Hips that a look down takes from the wall can be too far for this leg. The boot goes up the rock then until it reaches.
        const float reach = kReach * length, along = core::Dot(from, up), square = along * along - core::Dot(from, from) + reach * reach;
        return at + up * (square > 0 && along < 0 ? std::max(0.f, -along - std::sqrt(square)) : 0.f);
    };
    for (int pass = 0; pass < 4; ++pass) {
        const auto at = ankle();
        const auto leg = KneeOn(normal, up, out, hip, hip_from_wall, at, thigh, shin).at - at;
        heel = std::clamp(std::atan2(core::Dot(leg, up), core::Dot(leg, normal)) - kAnkleBends, 0.f, kHeelOff);
    }
    // First the toes to their place, and then about them until both edges of the sole are as far from the rock.
    const auto toes = across * to_ball.x + toward_toes(), axis = Unit(toes);
    const auto beside = [&](Vec3 v) { return v - axis * core::Dot(v, axis); };
    const auto turn = core::RotationBetween(to_ball, toes);
    const auto level_out = core::RotationBetween(beside(core::Rotate(turn, {1, 0, 0})), beside(across));
    return WallStep{ankle(), KneeOn(normal, up, out, hip, hip_from_wall, ankle(), thigh, shin).way, core::Multiply(level_out, turn), part};
}

}  // namespace ds2
