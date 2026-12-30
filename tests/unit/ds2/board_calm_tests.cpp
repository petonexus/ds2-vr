// The rider's hips stay under his eyes while the game throws him to the inside of a bend, and his feet stay on the board.
#include "ds2/board_calm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>

#include "core/stance.h"
#include "decima/hand_state.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/level_frame.h"

namespace {

using core::Vec3;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "board calm: %s\n", why);
    std::exit(1);
}

constexpr ds2::ArmAnchor kEyes{{0, 0, 1.55f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
constexpr core::Pose kRest{{}, {0, 0, -core::Stance::kEyeSetback}};  // a level head over the body, as the session gives it

// A rider side on to the board, with bent knees, thrown `out` metres to his right with the shoulders twice as far as the hips. The
// shoulders of S075 / 004 went from 83 cm to the left of the eyes to 61 to the right.
decima::ArmPoseSample Rider(float out) {
    decima::ArmPoseSample pose{};
    const Vec3 hips{out * .5f, -.05f, .95f - std::abs(out) * .15f}, chest{out, -.05f, 1.18f - std::abs(out) * .2f};
    pose.spine = std::array<Vec3, decima::kSpineJoints>{hips, hips + (chest - hips) * .33f, hips + (chest - hips) * .66f, chest};
    const Vec3 across{.12f, -.13f, 0};
    pose.joints[0].model = chest - across + Vec3{0, 0, .1f};
    pose.joints[3].model = chest + across + Vec3{0, 0, .1f};
    decima::ArmPoseSample::Legs legs{hips, {}};
    for (const std::size_t side : {0u, 1u}) {
        const float s = side ? 1.f : -1.f;
        const auto hip = hips + across * (.6f * s), ankle = Vec3{.2f * s, -.25f * s, .12f};
        legs.joints[side] = {hip, (hip + ankle) * .5f + Vec3{.1f, .1f, 0}, ankle};
    }
    pose.legs = legs;
    return pose;
}

// What is written for a rider whose hips go that far.
std::optional<ds2::BodyLift> Lift(const decima::ArmPoseSample& native, const ds2::RiderHold& hold, const core::Pose& head = kRest) {
    return ds2::LiftBody(native, kEyes, head, ds2::SizeFor(1.65f), 0, {}, {}, hold);
}

struct Drawn {
    Vec3 hips, shoulders;
};
Drawn Draw(const decima::ArmPoseSample& native, const std::optional<ds2::BodyLift>& lift, const core::Pose& head = kRest, float level = 1) {
    const auto pose = lift ? ds2::Lifted(native, *lift) : native;
    const auto torso = ds2::StandUnderHead(pose, kEyes, head, 1, ds2::ArmView::Board, {}, 0, level);
    Check(torso.has_value(), "the rider has a trunk");
    const auto middle = (pose.joints[0].model + pose.joints[3].model) * .5f;
    return {core::Apply(torso->spine.front(), pose.spine->front()), core::Apply(torso->spine.back(), middle)};
}

void TheTrunkStaysUnderTheEyes() {
    ds2::BoardCalm calm;
    float drawn_most = 0, native_most = 0, before = 0;
    for (int i = 0; i < 90 * 12; ++i) {
        const float t = static_cast<float>(i) / 90;
        const auto native = Rider(.8f * std::sin(2.5f * t) * std::min(1.f, t / 2));
        const auto lift = Lift(native, calm.Follow(native, kEyes, kRest, true, 1000.f / 90));
        Check(lift.has_value() || i == 0, "the rider is held");
        if (!lift) continue;
        const auto drawn = Draw(native, lift);
        for (const std::size_t side : {0u, 1u}) {
            const auto& leg = native.legs->joints[side];
            const auto& moves = lift->lower.legs[side];
            Check(core::Length(core::Apply(moves[2], leg[2]) - leg[2]) < .001f, "his feet stay on the board");
            Check(core::Length(core::Apply(moves[0], leg[1]) - core::Apply(moves[1], leg[1])) < .06f, "and his legs whole");
            Check(core::Length(core::Apply(moves[0], leg[0]) - leg[0] - lift->lower.hips.move) < .001f, "under his hips");
        }
        if (t > 2) {
            drawn_most = std::max({drawn_most, std::abs(drawn.shoulders.x), std::abs(drawn.hips.x)});
            native_most = std::max(native_most, std::abs(Draw(native, {}).hips.x));
            Check(std::abs(drawn.shoulders.x - before) < .02f, "without a jump");
        }
        before = drawn.shoulders.x;
    }
    Check(native_most > .35f && drawn_most < .10f, "a bend moves the trunk in the view by less than a hand's width");
}

void ItComesInSlowly() {
    ds2::BoardCalm calm;
    const auto native = Rider(.8f);
    float before = 0;
    for (int i = 0; i < 90; ++i) {
        const float at = calm.Follow(native, kEyes, kRest, true, 11).hips.x;
        Check(std::abs(at - before) < .015f, "getting on moves him bit by bit");
        before = at;
    }
    Check(before < -.3f, "to under the head");
    const float held = before;
    for (int i = 0; i < 90; ++i) {
        const float at = calm.Follow(native, kEyes, kRest, false, 11).hips.x;
        Check(at >= before && at - before < .04f, "getting off too");
        if (i == 11) Check(at / held < .4f, "as fast as the trunk comes to hang from his head on foot");
        before = at;
    }
    Check(before == 0, "off the board the body is the game's");
    Check(std::abs(calm.Follow(native, kEyes, kRest, true, 11).hips.x) < .01f, "and the next ride begins with the game's");
    for (int i = 0; i < 90; ++i) before = calm.Follow(native, kEyes, kRest, true, 11).hips.x;
    for (int i = 0; i < 5; ++i) before = calm.Follow(native, kEyes, kRest, false, 11).hips.x;
    for (int i = 0; i < 90; ++i) {
        const float at = calm.Follow(native, kEyes, kRest, true, 11).hips.x;
        Check(at <= before && before - at < .035f, "a moment off the board does not shake him");
        before = at;
    }
    Check(before < -.3f, "and brings him back under the head");
}

// The eyes keep their height over the board, so the trunk under them does too. It goes down only with the head in the room.
void OnlyHisOwnCrouchTakesHimDown() {
    ds2::BoardCalm calm;
    auto native = Rider(0);
    for (int i = 0; i < 90; ++i) calm.Follow(native, kEyes, kRest, true, 11);
    const auto drawn = [&](const core::Pose& head) {
        const auto hold = calm.Follow(native, kEyes, head, true, 11);
        return Draw(native, Lift(native, hold, head), head);
    };
    const auto stood = drawn(kRest);
    Check(stood.shoulders.z > kEyes.eyes.z - .32f && stood.shoulders.z < kEyes.eyes.z - .26f, "the shoulders hang as low under the eyes as riding straight on");
    for (auto& joint : *native.spine) joint.z -= .2f;
    for (const int side : {0, 3}) native.joints[static_cast<std::size_t>(side)].model.z -= .2f;
    native.legs->hips.z -= .2f;
    for (auto& leg : native.legs->joints) leg[0].z -= .2f;
    auto low = stood;
    for (int i = 0; i < 600; ++i) low = drawn(kRest);
    Check(core::Length(low.hips - stood.hips) < .005f && core::Length(low.shoulders - stood.shoulders) < .005f, "a rider whom the game bends down stays where he was in the view");
    core::Pose crouch = kRest;
    crouch.position.y = -.2f;
    low = drawn(crouch);
    Check(std::abs(stood.shoulders.z - low.shoulders.z - .2f) < .02f && std::abs(stood.hips.z - low.hips.z - .2f) < .02f, "his own crouch takes the whole trunk down");
}

// S047 / 004: the middle of the shoulders, the hips and the feet in centimetres to the right, up and back from the eyes, and
// the degrees that the chest faces to the left. In his headset the inside of the collar and the pack filled the view in such a bend.
struct Seen {
    Vec3 shoulders, hips, left, right;
    float faces;
};
constexpr Seen kStraight{{12, -45, 17}, {-7, -82, 22}, {2, -134, -35}, {8, -161, 32}, -54};
constexpr Seen kLeft{{-79, -78, -6}, {-75, -118, -1}, {-10, -134, -43}, {-2, -155, 26}, -54};
constexpr Seen kRight{{91, -85, 62}, {62, -109, 38}, {6, -137, -29}, {7, -183, 28}, -24};

decima::ArmPoseSample From(const Seen& a, const Seen& b, float part, const ds2::ArmAnchor& eyes = kEyes) {
    const auto at = [&](Vec3 from, Vec3 to) {
        const auto v = (from + (to - from) * part) * .01f;
        return eyes.eyes + eyes.right * v.x + eyes.up * v.y + eyes.back * v.z;
    };
    const auto shoulders = at(a.shoulders, b.shoulders), hips = at(a.hips, b.hips);
    const float faces = std::lerp(a.faces, b.faces, part) * std::numbers::pi_v<float> / 180;
    const auto across = eyes.right * std::cos(faces) - eyes.back * std::sin(faces), ahead = core::Cross(eyes.up, across);
    decima::ArmPoseSample pose{};
    pose.joints[0].model = shoulders - across * .18f;
    pose.joints[3].model = shoulders + across * .18f;
    const auto chest = hips + (shoulders - hips) * .75f;
    pose.spine = std::array<Vec3, decima::kSpineJoints>{hips, hips + (chest - hips) * .33f, hips + (chest - hips) * .66f, chest};
    decima::ArmPoseSample::Legs legs{hips, {}};
    for (const std::size_t side : {0u, 1u}) {
        const auto hip = hips + across * (side ? .1f : -.1f), ankle = side ? at(a.right, b.right) : at(a.left, b.left);
        const float half = core::Length(ankle - hip) * .5f, bent = std::sqrt(std::max(.0001f, .43f * .43f - half * half));
        legs.joints[side] = {hip, (hip + ankle) * .5f + ahead * bent, ankle};
    }
    pose.legs = legs;
    return pose;
}

// Steer at full lock and look down into the turn.
void TheBendHeSawKeepsTheTrunkUpright() {
    for (const auto& bend : {kLeft, kRight}) {
        ds2::BoardCalm calm;
        const float to_the_side = bend.hips.x < 0 ? .3f : -.3f, down = -.18f;  // half of 34 and of 21 degrees
        const core::Pose looks{core::Multiply({0, std::sin(to_the_side), 0, std::cos(to_the_side)}, {std::sin(down), 0, 0, std::cos(down)}), kRest.position};
        std::optional<Drawn> first;
        std::array<Vec3, 2> knees{};
        for (int i = 0; i < 270; ++i) {
            const auto native = From(kStraight, bend, std::clamp((static_cast<float>(i) - 90) / 40, 0.f, 1.f));
            const auto lift = Lift(native, calm.Follow(native, kEyes, looks, true, 11), looks);
            if (i < 80) continue;
            Check(lift.has_value(), "held all through");
            const auto pose = ds2::Lifted(native, *lift);
            const auto torso = ds2::StandUnderHead(pose, kEyes, looks, 1, ds2::ArmView::Board, {}, 0, 1);
            const auto drawn = Draw(native, lift, looks);
            const auto left = core::Apply(torso->spine.back(), pose.joints[0].model), right = core::Apply(torso->spine.back(), pose.joints[3].model);
            const auto line = right - left, trunk = drawn.shoulders - drawn.hips;
            Check(std::hypot(trunk.x, trunk.y) < .20f && trunk.z > .33f, "the trunk stands upright");
            Check(std::abs(line.z) < .10f, "and its shoulders are level");
            Check(std::abs(std::atan2(line.y, line.x)) < .35f, "with the chest ahead");
            Check(drawn.shoulders.z < kEyes.eyes.z - .22f, "the collar never comes up to the face");
            if (!first) first = drawn;
            Check(core::Length(drawn.hips - first->hips) < .06f && core::Length(drawn.shoulders - first->shoulders) < .06f, "nothing of it moves in the view");
            for (const std::size_t side : {0u, 1u}) {
                const auto& leg = native.legs->joints[side];
                Check(core::Length(core::Apply(lift->lower.legs[side][2], leg[2]) - leg[2]) < .001f, "the feet are where the board is");
                const auto knee = core::Apply(lift->lower.legs[side][0], leg[1]);
                if (i == 80) knees[side] = knee;
                Check(core::Length(knee - knees[side]) < .24f, "and the knees move by half of the game's at most");
            }
        }
    }
}

// A second of full stick on the joined night version (S046 / 023): the game had his shoulders 88 cm beside the eyes and
// 98 under them.
void ADeepBendDoesNotLetHimGo() {
    ds2::BoardCalm calm;
    const auto lean = [](float part) {
        auto pose = Rider(0);
        const auto move = [part](Vec3& at, float out, float down) { at = at - Vec3{out * part, 0, down * part}; };
        for (std::size_t i = 0; i < pose.spine->size(); ++i) move((*pose.spine)[i], .78f + .03f * i, .55f + .01f * i);
        for (const std::size_t shoulder : {0u, 3u}) move(pose.joints[shoulder].model, .88f, .68f);
        move(pose.legs->hips, .78f, .55f);
        for (auto& leg : pose.legs->joints) move(leg[0], .78f, .55f);
        return pose;
    };
    for (int i = 0; i < 90; ++i) calm.Follow(lean(0), kEyes, kRest, true, 11);
    std::optional<Drawn> before;
    for (int i = 0; i <= 90; ++i) {
        const auto native = lean(std::min(1.f, static_cast<float>(i) / 45));
        const auto lift = Lift(native, calm.Follow(native, kEyes, kRest, true, 11));
        Check(lift.has_value() || i == 0, "the deepest bend holds him too");
        if (!lift) continue;
        const auto drawn = Draw(native, lift);
        Check(!before || core::Length(drawn.hips - before->hips) < .04f, "and his hips never jump");
        Check(std::abs(drawn.shoulders.x) < .30f, "with the shoulders near the eyes");
        before = drawn;
    }
}

// S088 / 003: the board leans into the bend, and his model with it, while the eyes stay level. The trunk stood upright in
// the model. So it lay across the view by as much as the board leaned, with the hips at 40 cm to the right and 45 under the eyes in the
// bend to the left, and at 26 to the left and 52 under them in the other. His back and what hangs on it came round into the view.
struct Bend {
    Seen seen;
    float leans;  // degrees of the board to the left
};
constexpr Bend kFullLeft{{{-80, -81, -8}, {-77, -121, -2}, {-10, -136, -42}, {-1, -157, 26}, -56}, 42};
constexpr Bend kFullRight{{{78, -92, 23}, {39, -110, 21}, {9, -136, -31}, {13, -170, 32}, -94}, -32};

void ABoardThatLeansDoesNotLeanTheTrunkInTheView() {
    for (const auto& bend : {kFullLeft, kFullRight}) {
        ds2::ArmSampleTrial trial;
        Check(trial.Begin(1000, 5, 60'000), "start a pose lease");
        ds2::ArmPacket input{};
        input.id = trial.id();
        input.head = kRest;
        input.grips = {core::Pose{{}, {-.17f, -.2f, -.42f}}, core::Pose{{}, {.17f, -.2f, -.42f}}};
        std::optional<Drawn> first;
        std::uint64_t now = 1000;
        for (int i = 0; i < 240; ++i) {
            const float part = std::clamp((static_cast<float>(i) - 100) / 40, 0.f, 1.f), a = part * bend.leans * std::numbers::pi_v<float> / 180;
            const ds2::ArmAnchor eyes{kEyes.eyes, {std::cos(a), 0, -std::sin(a)}, {std::sin(a), 0, std::cos(a)}, {0, -1, 0}};
            const auto native = From(kStraight, bend.seen, part, eyes);
            input.tick = now += 11;
            Check(trial.Submit(input, now) == ds2::ArmPacketReply::Accepted, "take the packet");
            Check(trial.Observe(native, eyes, {}, now, {}, ds2::ArmView::Board), "pose the rider");
            const auto moves = ds2::MovesOf(*trial.report().current, false, false);
            if (i < 80) continue;
            Check(moves.spine && moves.lower, "held all through");
            const auto left = core::Apply(moves.spine->back(), native.joints[0].model), right = core::Apply(moves.spine->back(), native.joints[3].model);
            const Drawn drawn{eyes.FromEyes(core::Apply(moves.lower->hips, native.legs->hips)), eyes.FromEyes((left + right) * .5f)};
            if (!first) first = drawn;
            const float hips = core::Length(drawn.hips - first->hips), shoulders = core::Length(drawn.shoulders - first->shoulders);
            if (hips > .06f || shoulders > .06f)
                std::fprintf(stderr, "leaning %.0f degrees: hips %.2f %.2f %.2f, shoulders %.2f %.2f %.2f\n", a * 57.3f, drawn.hips.x, drawn.hips.y,
                             drawn.hips.z, drawn.shoulders.x, drawn.shoulders.y, drawn.shoulders.z);
            Check(hips < .06f && shoulders < .06f, "the trunk stays under level eyes however far the board leans");
            Check(std::abs(eyes.FromEyes(right).y - eyes.FromEyes(left).y) < .10f, "with level shoulders");
            for (const std::size_t side : {0u, 1u}) {
                const auto& leg = native.legs->joints[side];
                Check(core::Length(core::Apply(moves.lower->legs[side][2], leg[2]) - leg[2]) < .001f, "and his feet on the board");
            }
        }
    }
}

// Shoulders that he wants lower take the hips along, and the feet stay on the board.
void HisShouldersGoLowerOnTheBoardToo() {
    const auto native = Rider(0);
    const auto drawn = [&](float lower) {
        auto eyes = ds2::LevelFrame({0, 0, 1}).Into(kEyes);
        eyes.shoulders_lower = lower;
        eyes = ds2::LevelFrame({0, 0, 1}).Into(eyes);  // which the way through level axes does not lose
        ds2::BoardCalm calm;
        for (int i = 0; i < 90; ++i) calm.Follow(native, eyes, kRest, true, 11);
        const auto lift = ds2::LiftBody(native, eyes, kRest, ds2::SizeFor(1.65f, lower), 0, {}, {}, calm.Follow(native, eyes, kRest, true, 11));
        Check(lift.has_value(), "the rider is held");
        for (const std::size_t side : {0u, 1u})
            Check(core::Length(core::Apply(lift->lower.legs[side][2], native.legs->joints[side][2]) - native.legs->joints[side][2]) < .001f, "on feet that stay");
        const auto pose = ds2::Lifted(native, *lift);
        const auto torso = ds2::StandUnderHead(pose, eyes, kRest, 1, ds2::ArmView::Board, {}, 0, 1);
        const auto middle = (pose.joints[0].model + pose.joints[3].model) * .5f;
        return Drawn{core::Apply(torso->spine.front(), pose.spine->front()), core::Apply(torso->spine.back(), middle)};
    };
    const auto today = drawn(0), lower = drawn(.06f);
    Check(std::abs(today.shoulders.z - lower.shoulders.z - .06f) < .01f && std::abs(today.hips.z - lower.hips.z - .06f) < .01f, "the whole trunk goes down by what he asks for");
}

void PickupGivesBackTheFingers() {
    auto pose = Rider(0);
    pose.map = {123, 16, {1, 2, 3, 6, 7, 8}};
    for (const std::size_t shoulder : {0u, 3u}) {
        pose.joints[shoulder + 1].model = pose.joints[shoulder].model - Vec3{0, 0, .28f};
        pose.joints[shoulder + 2].model = pose.joints[shoulder + 1].model + Vec3{0, .24f, 0};
    }
    ds2::ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 5000), "start a pose lease on the board");
    ds2::ArmPacket input{};
    input.id = trial.id();
    input.tick = 1000;
    input.head = kRest;
    input.grips = {core::Pose{{}, {-.28f, -.5f, -.20f}}, core::Pose{{}, {.28f, -.5f, -.20f}}};
    decima::HandState rider{};
    rider.action = 14;
    for (const auto carrying : {true, false}) {
        rider.cargo[0] = carrying;
        for (int i = 0; i < 50; ++i) {
            input.tick += 10;
            Check(trial.Submit(input, input.tick) == ds2::ArmPacketReply::Accepted, "accept tracked hands");
            Check(trial.Observe(pose, kEyes, decima::HoldingHands(rider, true), input.tick, {}, ds2::ArmView::Board), "solve both arms");
        }
        const auto moves = ds2::MovesOf(*trial.report().current, true, false);
        Check(moves.arms[0] && moves.arms[1] && moves.arms[1]->own > .99f, "the free hand keeps its tracked fingers");
        Check(carrying ? moves.arms[0]->own < .01f : moves.arms[0]->own > .99f, "after stowing, the grasp yields to the actual grip");
    }
}

void WithoutLegsNothing() {
    ds2::BoardCalm calm;
    auto native = Rider(0);
    native.legs.reset();
    Check(core::Length(calm.Follow(native, kEyes, kRest, true, 1000).hips) == 0, "a body without named legs is left alone");
}

}  // namespace

int main() {
    TheTrunkStaysUnderTheEyes();
    ItComesInSlowly();
    OnlyHisOwnCrouchTakesHimDown();
    TheBendHeSawKeepsTheTrunkUpright();
    ADeepBendDoesNotLetHimGo();
    ABoardThatLeansDoesNotLeanTheTrunkInTheView();
    HisShouldersGoLowerOnTheBoardToo();
    PickupGivesBackTheFingers();
    WithoutLegsNothing();
}
