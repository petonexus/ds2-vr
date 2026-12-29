#include "ds2/arm_retarget.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ds2 {
namespace {

struct NativeArm {
    core::Vec3 shoulder, elbow, wrist;
    float upper_length, forearm_length;
};

bool Finite(core::Vec3 point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

bool ValidMap(const decima::ArmJointMap& map) noexcept {
    for (auto entry = map.indices.begin(); entry != map.indices.end(); ++entry) {
        if (*entry < 0 || *entry >= map.joint_count || std::find(map.indices.begin(), entry, *entry) != entry) return false;
    }
    return true;
}

std::optional<NativeArm> ObservedArm(const decima::ArmPoseSample& native, std::size_t side) noexcept {
    const auto shoulder = native.joints[3 * side].model;
    const auto elbow = native.joints[3 * side + 1].model;
    const auto wrist = native.joints[3 * side + 2].model;
    const float upper = core::Length(elbow - shoulder);
    const float forearm = core::Length(wrist - elbow);
    if (!std::isfinite(upper + forearm) || upper < 0.0001f || forearm < 0.0001f) return {};
    return NativeArm{shoulder, elbow, wrist, upper, forearm};
}

// A hand as its fingers leave the wrist, and as the index finger lies from the little one. The third axis follows.
std::optional<core::Quat> HandTurn(core::Vec3 fingers, core::Vec3 thumbward) noexcept {
    const float length = core::Length(fingers);
    if (!(length > 0.0001f)) return {};
    fingers = fingers * (1 / length);
    thumbward = thumbward - fingers * core::Dot(thumbward, fingers);
    const float width = core::Length(thumbward);
    if (!(width > 0.0001f)) return {};
    thumbward = thumbward * (1 / width);
    return core::FromAxes(fingers, thumbward, core::Cross(fingers, thumbward));
}

// The trunk as the arms see it: where it carries them, and which way it faces.
struct Chest {
    core::RigidMove carry;
    core::Vec3 right{1, 0, 0}, forward{0, 1, 0}, up{0, 0, 1};

    core::Vec3 FromSide(core::Vec3 v, float outward) const noexcept {
        return {core::Dot(v, right) * outward, core::Dot(v, forward), core::Dot(v, up)};
    }
};

// Where a relaxed elbow goes for a hand in the direction `to` from its shoulder, both as outward, forward and up. A hand
// in front leaves it hanging, one at the hip sends it back, one overhead out and forward. Each main direction counts by
// its square, so the elbow swings evenly from one to the next. Behind the back the other two decide.
core::Vec3 ElbowSide(core::Vec3 to, bool oriented) noexcept {
    const auto outward = to.x > 0 ? core::Vec3{0, -0.6f, -1} : core::Vec3{0.1f, 0.3f, -1};
    // With a tracked palm in front the relaxed elbow stood against the ribs. Swing it a little farther out and up.
    // Fade before the wrist crosses the chest or reaches the hip, and leave a position-only fallback alone.
    const auto front = oriented ? std::clamp((to.y - 0.6f) / 0.35f, 0.f, 1.f) : 0.f;
    const auto forward = to.y > 0 ? core::Vec3{0.35f * (1 + front), 0, -1} : core::Vec3{};
    const auto upward = to.z > 0 ? core::Vec3{1, 0.7f, 0} : core::Vec3{0.35f, -1, 0};
    return outward * (to.x * to.x) + forward * (to.y * to.y) + upward * (to.z * to.z);
}

// The thumb's inward part across the reach, less that of a thumb pointing up.
float InwardRoll(core::Vec3 to, core::Vec3 thumb) noexcept {
    return core::Dot(thumb, to) * to.x - thumb.x - to.x * to.z;
}

// How far the forearm's roll moves the elbow from where ElbowSide has it, as outward, forward and up. A relaxed elbow hangs
// away from the thumb, so the part of `thumb` across the forearm `to` (both as outward, forward and up) says how far it is
// rolled: thumb up changes nothing, thumb inward (palm-down) lifts the elbow and swings it out, thumb outward (palm-up) drops
// it and tucks it in. Only the sideways part counts, and it shrinks smoothly as the thumb turns along the forearm, so no roll
// makes the elbow jump. A hand behind the shoulders has little pull of its own on the elbow, which the roll could cancel and
// throw the elbow to the other side, so the roll counts in full only for a hand well in front and fades to nothing level with
// the shoulder.
core::Vec3 RollSide(core::Vec3 to, core::Vec3 thumb) noexcept {
    constexpr float kOut = 0.6f;  // out: a thumb fully inward swings the pole 0.6 of ElbowSide's hanging length out
    constexpr float kUp = 0.55f;  // up: the elbow still rises and rotates away when the hand rests palm down
    const float inward = InwardRoll(to, thumb);
    const float ahead = std::clamp(2 * to.y, 0.f, 1.f);         // in full from 30 degrees in front of the shoulder
    // Leave a little travel for the last part of a roll, when the wrist itself is moving back inward.
    // As the wrist rolls inward it takes away lateral reach. Keep lifting the bend toward its widest point.
    const float rise = kUp + .17f * std::max(0.f, inward);
    // Small rolls share the movement with the wrist and shoulder. A softer elbow response there
    // leaves travel for the same roll while the native idle animation lowers the shoulder.
    const float near_neutral = std::max(0.f, 1 - std::abs(inward) / .78f);
    const float sweep = inward * (1 - .95f * near_neutral * near_neutral);
    return core::Vec3{kOut, 0, rise} * (sweep * (0.85f + 0.15f * inward * inward) * ahead);
}

// `second` after `first`, for the part that `first` takes.
core::RigidMove Both(const core::RigidMove& first, const core::RigidMove& second, core::Vec3 pivot) noexcept {
    return {core::Multiply(second.rotation, first.rotation), pivot, core::Apply(second, core::Apply(first, pivot)) - pivot};
}

// Half of the hand's roll belongs to the forearm, as the two bones in it cross.
void ShareRoll(core::ArmIkResult& arm) noexcept {
    const auto bone = arm.solved_wrist - arm.solved_elbow;
    const auto axis = bone * (1 / core::Length(bone));
    const auto turn = core::Multiply(arm.hand.rotation, core::Conjugate(arm.forearm.rotation));
    const float sine = core::Dot({turn.x, turn.y, turn.z}, axis);
    const float half = 0.5f * std::atan2(turn.w < 0 ? -sine : sine, std::abs(turn.w));
    const auto along = axis * std::sin(half);
    arm.forearm.rotation = core::Multiply({along.x, along.y, along.z, std::cos(half)}, arm.forearm.rotation);
}

struct HandTarget {
    core::Quat from, to;
};

// `side` turned about the reach `to` towards `rest` by that share, all as outward, forward and up.
core::Vec3 Towards(core::Vec3 side, core::Vec3 rest, core::Vec3 to, float share) noexcept {
    side = side - to * core::Dot(side, to);
    rest = rest - to * core::Dot(rest, to);
    const float turn = std::atan2(core::Dot(core::Cross(side, rest), to), core::Dot(side, rest)) * share;
    const auto axis = to * std::sin(turn / 2);
    return core::Rotate({axis.x, axis.y, axis.z, std::cos(turn / 2)}, side);
}

float Ease(float t) noexcept {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Takes the elbow from the pull `rest` of a relaxed arm to where the hand says it is, all as outward, forward and up. The hand
// lies along the forearm unless the wrist bends, so the elbow is on the other side of the wrist from the fingers. The part of
// that across the reach `to` tells how high the player holds the elbow: raising both elbows with the hands still turns the
// fingers inward, and nothing else in the tracked pose shows it. A nearly straight arm leaves almost no such part, and fingers
// that point back at the shoulder are a bent wrist, so in both the relaxed elbow decides.
// It is a turn about the reach and not a sum of two pulls, which would cancel and throw the elbow over. The turn fades as the
// hand comes to say the very opposite, up and through the chest, so it never has to choose a way around.
core::Vec3 FollowHand(core::Vec3 rest, core::Vec3 to, core::Vec3 fingers, core::Vec3 thumb) noexcept {
    // A raised elbow turns the palm down too. Without that the hand may only be bent to point something ahead, so follow half
    // as much. An elbow in and under the relaxed one would be in the ribs: that is nearly always the wrist.
    constexpr float kFollow = .75f, kThumbUp = .3f, kInward = .15f;
    constexpr float kSteady = .4f;  // the across part where half of it counts: about 24 degrees of wrist in a straight arm
    constexpr float kOpposed = 2.f, kPi = std::numbers::pi_v<float>;
    // A fist holds the controller with its top leaning 20 degrees away from the forearm (the hold of lab/trials/roll.py), so
    // the forearm lies that far from the fingers towards the thumb, and rolling it about itself does not move it.
    const auto forearm = fingers * .9397f + thumb * .3420f;
    const float along = core::Dot(forearm, to);
    const auto across = to * along - forearm;
    rest = rest - to * core::Dot(rest, to);
    const float size = core::Dot(across, across);
    const float angle = std::atan2(core::Dot(core::Cross(across, rest), to), core::Dot(across, rest));  // positive goes out and up
    const float trust = size / (size + kSteady * kSteady) * Ease((along + .1f) / .4f);
    const float palm_down = std::clamp(-core::Cross(thumb, fingers).z, 0.f, 1.f);
    const float turn = angle * trust * (angle < 0 ? kInward : std::lerp(kThumbUp, kFollow, palm_down)) *
                       (1 - Ease((std::abs(angle) - kOpposed) / (kPi - kOpposed)));
    const auto v = to * -std::sin(turn / 2);
    return core::Rotate({v.x, v.y, v.z, std::cos(turn / 2)}, rest);
}

// The sleeve follows a little of the jacket's tilt. Measure from its actual socket
// to the carried shoulder, so turning the sleeve keeps the existing arm offset.
std::optional<core::Vec3> Clavicle(const decima::ArmPoseSample& native, std::size_t side, const Torso& torso,
                                    core::Vec3 shoulder) noexcept {
    if (!native.sockets[side] || native.map.clavicles[0] < 0 || native.map.clavicles[1] < 0) return {};
    const auto sleeve = torso.clavicles.value_or(torso.spine.back());
    const auto bone = shoulder - core::Apply(sleeve, *native.sockets[side]);
    const float radius = core::Length(bone);
    if (!(radius > .06f && radius < .26f)) return {};
    return bone;
}

// Reaching down for cargo or up over the head can use all the shoulder glide.
// Use the actual clavicle as a short third link. A bone pointing along the reach
// has little leverage. Its tangent component vanishes before the axis can flip.
std::optional<core::Quat> ExtendClavicle(core::Vec3 bone, core::Vec3 reach, float full, float part, float lift) noexcept {
    const float radius = core::Length(bone), distance = core::Length(reach);
    if (!(distance > full && std::isfinite(distance))) return {};
    const auto axis = core::Cross(bone, reach);
    const float area = core::Length(axis);
    // Over the first two centimetres let the arc take up to two thirds of the
    // additional reach. Its usefulness falls with the square of the leverage.
    constexpr float limit = .02f;
    const float extra = distance - full;
    const float arc = extra < limit ? .5f * extra * extra / limit : extra - .5f * limit;
    const float tangent = area / (radius * distance);
    const float share = (2.f / 3) * tangent * tangent;
    float sweep = share * tangent * arc / radius;
    // When the learned standing height settles, an overhead reach can run out
    // of glide. Turn the clavicle just far enough to leave a few mm of travel
    // for the next breath. Keep a nearly straight chain away from its pole.
    constexpr float kReserve = .008f;
    const float safe = full + decima::ArmMove::kMaximumGlide - kReserve;
    if (lift > 0 && distance > safe && tangent > .30f) {
        const auto goal = bone + reach;
        const float span = core::Length(goal);
        const float cosine = (span * span + radius * radius - safe * safe) / (2 * span * radius);
        const float bearing = std::atan2(area, core::Dot(bone, goal));
        const float need = bearing - std::acos(std::clamp(cosine, -1.f, 1.f));
        const float gain = lift * Ease((tangent - .30f) / .40f);
        sweep = std::lerp(sweep, std::max(sweep, need), gain);
    }
    const float angle = std::min(sweep, decima::ArmMove::kMaximumTurn) * part;
    if (!(angle > .00001f)) return {};
    const auto v = axis * (std::sin(angle / 2) / area);
    return core::Quat{v.x, v.y, v.z, std::cos(angle / 2)};
}

// In front of the shoulder a very close wrist can make the elbow snap as the arm
// unfolds. Let the clavicle swing back into the room left by the glide. Only the
// component away from the wrist may open the arm. Fade across the opposite shoulder.
std::optional<core::Quat> RetractClavicle(core::Vec3 bone, core::Vec3 reach, const ArmAnchor& anchor,
                                        float weight, float palm_side, float glide) noexcept {
    const float up = core::Dot(reach, anchor.up), ahead = -core::Dot(reach, anchor.back);
    const float active = weight * Ease((.30f - core::Length(reach)) / .18f) * Ease((up + .13f) / .16f) *
                         Ease((palm_side + .29f) / .45f);
    if (!(active > 0)) return {};
    const auto direction = anchor.back + anchor.up * (.10f * std::clamp(ahead / std::max(.05f, up), 0.f, 1.f));
    const auto axis = core::Cross(bone, direction);
    const float area = core::Length(axis), radius = core::Length(bone);
    if (!(area > .001f)) return {};
    const auto tangent = core::Cross(axis, bone) * (1 / (area * radius));
    const float away = -core::Dot(reach, tangent);
    const float outside = Ease((core::Dot(bone, reach + bone) / radius + .02f) / .08f);
    const float arc = std::min(.036f, .65f * (away - glide));
    const float angle = std::min(.25f, arc / radius) * active * outside;
    if (!(angle > .00001f)) return {};
    const auto v = axis * (std::sin(angle / 2) / area);
    return core::Quat{v.x, v.y, v.z, std::cos(angle / 2)};
}

// A wrist close to the face can fold the forearm against the biceps. Turning the elbow's
// pole only rotates that triangle. Draw the socket back and a little up, keeping the palm
// fixed. Ease out at the hip, across the chest and well before the arm reaches full length.
core::Vec3 OpenShoulder(const NativeArm& arm, const ArmAnchor& anchor, core::Vec3 reach, float palm_side,
                        float length, float weight) noexcept {
    const float ahead = -core::Dot(reach, anchor.back);
    const float up = core::Dot(reach, anchor.up);
    // Do not use this glide at the inner limit. There only a correction on the
    // axis of the wrist itself can keep the bend plane.
    const float folded = length - std::abs(arm.upper_length - arm.forearm_length);
    const float spare = arm.upper_length + arm.forearm_length - length;
    // Use the palm across the full width of the chest. A wrist rolls around that
    // point and would pull the whole shoulder across a narrow transition.
    const float share = weight * Ease((ahead - .005f) / .065f) * Ease((up + .12f) / .18f) *
                        Ease((palm_side + .29f) / .45f) * Ease((spare - decima::ArmMove::kMaximumGlide) / .19f) *
                        Ease((folded - .02f) / .06f);
    // Raising a socket directly under a wrist closes the arm again. Limit that component
    // by the room gained in front. Both together stay within the five-centimetre glide.
    const float lift = .018f * std::clamp(ahead / std::max(.01f, up), 0.f, 1.f);
    return (anchor.back * .046f + anchor.up * lift) * share;
}

// Limit reach in arm lengths (0.53 m). In S043, lengthening the bone moved the simulated wrist to 70 cm
// ahead of the eyes, but the visible glove stopped at 50 cm. Move the shoulder instead. Follow normal reach
// and ease the arm back toward the shoulder for extreme poses such as a controller left on a desk.
float FarthestHand(float distance) noexcept {
    constexpr float kFollows = 1.9f, kGivesUp = 2.3f;
    return std::lerp(kFollows, 1.f, Ease((distance - kFollows) / (kGivesUp - kFollows)));
}

std::optional<RetargetedArm> Solve(const NativeArm& arm, const Chest& chest, float outward, core::Vec3 fingers, core::Vec3 thumbward,
                                   core::Vec3 target, const std::optional<HandTarget>& hand, bool oriented, core::Vec3 retraction = {},
                                   ElbowTurn elbow = {}) noexcept {
    // Choose the elbow plane from the hand before the socket withdrew. A hand that came
    // up should not pull the elbow down just because the shoulder came up with it.
    const auto reach = target - arm.shoulder + retraction;
    const float distance = core::Length(reach);
    if (!std::isfinite(distance)) return {};
    // The animated elbow swings with every step, so only the hand has a say in where it goes: where it is, and how it is rolled.
    const auto out = chest.right * outward;
    const auto to = chest.FromSide(reach, outward) * (1 / std::max(distance, 0.001f));
    const auto thumb = chest.FromSide(thumbward, outward);
    auto side = ElbowSide(to, oriented) + RollSide(to, thumb);
    if (oriented) side = FollowHand(side, to, chest.FromSide(fingers, outward), thumb);
    if (elbow.hangs > 0) side = Towards(side, ElbowSide(to, oriented), to, elbow.hangs);
    const float opened = core::Length(retraction) / decima::ArmMove::kMaximumGlide;
    side = side + core::Vec3{.025f, -.10f, .16f} * opened;
    side.x = std::max(side.x, 0.f);  // tucked in, the elbow hangs under the shoulder and never goes through the chest
    auto bend = out * side.x + chest.forward * side.y + chest.up * side.z;
    if (elbow.swing != 0 && distance > .001f) {
        const auto axis = reach * (std::sin(elbow.swing / 2) / distance);
        bend = core::Rotate({axis.x, axis.y, axis.z, std::cos(elbow.swing / 2)}, bend);
    }
    const auto pole = arm.shoulder + bend;
    const float whole = arm.upper_length + arm.forearm_length;
    const float farthest = FarthestHand(core::Length(target - arm.shoulder) / whole);
    const core::ArmIkInput input{arm.shoulder, arm.elbow, arm.wrist, target, pole, hand.has_value(),
                                hand ? hand->to : core::Quat{}, hand ? hand->from : core::Quat{}, farthest};
    auto solved = core::SolveArmIk(input);
    const float upper = core::Length(solved.solved_elbow - solved.solved_shoulder) / arm.upper_length;
    const float forearm = core::Length(solved.solved_wrist - solved.solved_elbow) / arm.forearm_length;
    if (solved.status == core::ArmIkStatus::Degenerate ||
        !(std::abs(upper - 1) <= .001f && std::abs(forearm - 1) <= .001f)) return {};
    if (hand) ShareRoll(solved);
    return RetargetedArm{arm.shoulder, solved, {}, solved.solved_shoulder - arm.shoulder};
}

}  // namespace

ArmAnchor BoardGripAnchor(const decima::ArmPoseSample& native, ArmAnchor anchor, const Torso& torso, float part) noexcept {
    const auto middle = (native.joints[0].model + native.joints[3].model) * 0.5f;
    const auto from_shoulders = anchor.eyes - torso.board_grip_center.value_or(core::Apply(torso.shoulders, middle));
    constexpr float kAhead = 0.025f;
    const float most_above = 0.41f + anchor.shoulders_lower;  // shoulders that he wants lower take his hands nowhere
    const auto ahead = std::max(0.f, -core::Dot(from_shoulders, anchor.back) - kAhead);
    const auto above = std::max(0.f, core::Dot(from_shoulders, anchor.up) - most_above);
    anchor.eyes = anchor.eyes + (anchor.back * ahead - anchor.up * above) * part;
    return anchor;
}

void AimBoardSleeves(const decima::ArmPoseSample& native, const Torso& torso, RetargetedArms& arms) noexcept {
    if (native.map.clavicles[0] < 0 || native.map.clavicles[1] < 0) return;
    const auto sleeve = torso.clavicles.value_or(torso.spine.back());
    for (std::size_t side = 0; side < arms.size(); ++side) {
        if (!arms[side] || !native.sockets[side]) continue;
        // Only a raised controller lifts the rider's sleeve. Aim from that
        // carried root without changing the shoulder used by the arm solver.
        const auto root = *native.sockets[side];
        const auto link = core::Rotate(sleeve.rotation, native.joints[3 * side].model - root);
        const auto reach = arms[side]->shoulder - core::Apply(sleeve, root);
        auto& glide = arms[side]->rider_glide;
        auto aim = reach - glide;
        const float length = core::Length(link), distance = core::Length(aim);
        if (!(length > .06f && length < .26f && distance > .01f && std::isfinite(distance))) continue;
        // The IK shoulder may travel partly across the sleeve. Use any
        // remaining swivel to bring its root closer to the moving jacket.
        // Carry the original socket-to-arm length around that arc.
        if (core::Dot(glide, glide) > 1.e-10f && core::Dot(reach, aim) > 0) {
            const float used = std::atan2(core::Length(core::Cross(link, aim)), core::Dot(link, aim));
            const float room = decima::ArmMove::kMaximumTurn - used;
            const float arc = std::atan2(core::Length(core::Cross(aim, reach)), core::Dot(aim, reach));
            if (room > 0 && arc > .00001f) {
                const auto turn = core::Between({}, core::RotationBetween(aim, reach), std::min(1.f, room / arc));
                aim = core::Rotate(turn, aim);
                glide = reach - aim;
            }
        }
        const auto axis = core::Cross(link, aim);
        const float area = core::Length(axis), along = core::Dot(link, aim);
        if (!(along > 0)) continue;
        if (area <= .000001f) {
            arms[side]->socket_turn.reset();
            continue;
        }
        const float angle = std::min(decima::ArmMove::kMaximumTurn, std::atan2(area, along)) *
                            Ease(along / (.25f * length * distance));
        const auto v = axis * (std::sin(angle / 2) / area);
        arms[side]->socket_turn = core::Quat{v.x, v.y, v.z, std::cos(angle / 2)};
    }
}

RetargetedArms ReachGrips(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const GripPoses& grips,
                          const std::optional<Torso>& torso, bool supporting_firearm,
                          std::array<bool, 2> tracked_wrists, bool on_lever, ElbowTurn left_elbow) noexcept {
    RetargetedArms result{};
    if (!ValidMap(native.map) || !OnShoulders(native, anchor)) return result;
    core::Vec3 support_shift{};
    for (const std::size_t side : {1, 0}) {  // solve the wrist carrying the firearm before its support
        Chest chest = torso ? Chest{torso->shoulders, torso->right, torso->forward, torso->up} : Chest{};
        if (!grips[side] || !Finite(grips[side]->position)) continue;
        const auto& grip = grips[side]->position;
        const auto palm = anchor.eyes + anchor.right * grip.x + anchor.up * grip.y + anchor.back * grip.z + support_shift;
        const auto turned = [&](core::Vec3 axis) {
            const auto v = core::Rotate(grips[side]->orientation, axis);
            return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z;
        };
        // OpenXR: the fist's tube runs along -Z from the little finger, and the palm faces +X of a left grip, -X of a right.
        const auto fingers = turned({0, -1, 0}), thumbward = turned({0, 0, -1}), facing = turned({side == 0 ? 1.f : -1.f, 0, 0});
        const auto& knuckles = native.hands[side];
        const float outward = side == 0 ? -1.f : 1.f;
        const auto animated = ObservedArm(native, side);
        if (!animated) continue;
        NativeArm arm = *animated;
        for (auto* joint : {&arm.shoulder, &arm.elbow, &arm.wrist}) *joint = core::Apply(chest.carry, *joint);
        core::Vec3 target;
        if (knuckles || tracked_wrists[side]) {
            // Tracking supplies the wrist target even on a frame without native finger joints.
            // Only the change to wrist rotation needs the animated knuckle basis.
            std::optional<HandTarget> hand;
            if (knuckles) {
                const auto carried = [&](core::Vec3 axis) { return core::Rotate(chest.carry.rotation, axis); };
                const auto from = HandTurn(carried(knuckles->middle - animated->wrist), carried(knuckles->index - knuckles->little));
                const auto to = HandTurn(fingers, thumbward);
                if (from && to) hand = HandTarget{*from, *to};
            }
            target = palm - fingers * kPalmAlong - facing * kPalmOff;
            const auto shift = [&](core::Vec3 by) {
                chest.carry.move = chest.carry.move + by;
                for (auto* joint : {&arm.shoulder, &arm.elbow, &arm.wrist}) *joint = *joint + by;
            };
            std::optional<core::Quat> turn;
            const auto bone = torso && !supporting_firearm ? Clavicle(native, side, *torso, arm.shoulder) : std::nullopt;
            const float bend = torso ? torso->bend : 0;
            const float upright = bone ? torso->shoulder_weight * Ease(1 - bend) : 0.f;
            const auto original = target - arm.shoulder;
            const float above = core::Dot(original, anchor.up);
            // The rider's hands have a lower neutral origin. Leave the ordinary pose
            // alone and allow the clavicle to lift only near an overhead reach.
            const float rider = bone ? torso->rider_weight * Ease((above - .32f) / .14f) : 0.f;
            const float raised = std::max(rider, upright * Ease((above - .20f) / .16f));
            const float low = bend * Ease((-above - .10f) / .20f) * Ease(-core::Dot(original, anchor.back) / .10f);
            // The shoulders rest behind the eyes, as a person's do. A person who reaches out brings the shoulder along.
            const float out = upright * Ease(-core::Dot(original, anchor.back) / .20f);
            if (bone && (low > 0 || raised > 0 || out > 0)) {
                turn = ExtendClavicle(*bone, original, arm.upper_length + arm.forearm_length, std::max({low, raised, out}), raised);
                if (turn) shift(core::Rotate(*turn, *bone) - *bone);
            }
            // When the game bends to pick up a piece the shoulders can dip under otherwise stationary hands.
            // Let each shoulder glide a little toward a wrist beyond full extension. The solver takes the arm out for what is left.
            const auto reach = target - arm.shoulder;
            const float length = core::Length(reach);
            const float beyond = length - arm.upper_length - arm.forearm_length;
            core::Vec3 glide{};
            // When reaching up, let the shoulder rise before the arm locks straight.
            // Round the last few centimetres with matching slopes at both ends.
            constexpr float kRise = .035f;
            const bool extending = beyond > 0 || (raised > 0 && beyond > -kRise);
            if (torso && extending && length > 0 && std::isfinite(length)) {
                const float extra = std::max(0.f, beyond);
                const bool holding = on_lever && side == 1;
                const float ordinary = std::lerp(extra * .65f, extra + std::min(.00015f, extra), holding ? 1.f : bend);
                const float span = beyond + kRise;
                const float up = beyond >= kRise ? beyond : span * span / (4 * kRise);
                const float travel = std::lerp(ordinary, up + std::min(.00015f, up), raised);
                const float most = holding ? decima::ArmMove::kLeverGlide : decima::ArmMove::kMaximumGlide;
                glide = reach * (std::min(most, travel) / length);
            } else if (torso && torso->shoulder_weight > 0 && !supporting_firearm && std::isfinite(length)) {
                const float palm_side = outward * core::Dot(palm - anchor.eyes, anchor.right);
                // A pronated wrist moves inward. Retaining more forward shoulder travel leaves room for the elbow to flare.
                const auto reach_axis = chest.FromSide(reach, outward) * (1.f / std::max(length, .001f));
                const auto thumb = chest.FromSide(thumbward, outward);
                const float inward = std::max(0.f, InwardRoll(reach_axis, thumb));
                const float thumb_up = std::max(0.f, thumb.z - core::Dot(thumb, reach_axis) * reach_axis.z);
                const float roll = inward > 0 ? std::atan2(inward, thumb_up) / (.5f * std::numbers::pi_v<float>) : 0.f;
                const float late_roll = std::max(0.f, 2.f * roll - 1.f);
                const float late_squared = late_roll * late_roll;
                const float shoulder_back = 1.f - late_squared * late_squared * Ease((reach_axis.y - .55f) / .35f);
                glide = OpenShoulder(arm, anchor, reach, palm_side, length, torso->shoulder_weight * shoulder_back);
                if (bone && !turn && upright > 0) {
                    turn = RetractClavicle(*bone, reach, anchor, upright * shoulder_back, palm_side, core::Length(glide));
                    if (turn) shift(core::Rotate(*turn, *bone) - *bone);
                }
            }
            // While bending, the socket can meet the wrist from above. Give it a little
            // travel along the same axis to keep the inner reach of the two bones intact.
            // Fade before the axis itself disappears, and leave both gun grips together.
            const auto retraction = extending ? core::Vec3{} : glide;
            const float inside = length - std::abs(arm.upper_length - arm.forearm_length) - .0002f;
            const float band = std::lerp(.012f, .020f, upright);
            if (torso && !supporting_firearm && (upright > 0 || bend > 0) && length > .0001f && inside < band) {
                const float fade = Ease((length - .01f) / .018f);
                const float need = inside < -band ? -inside : (band - inside) * (band - inside) / (4 * band);
                const float pull = std::min(decima::ArmMove::kMaximumGlide, need);
                // The two bones already meet at a partial bend. Finish the last
                // millimetres before the chest reaches its full forward tilt.
                const float left = std::max(0.f, 1 - 1.5f * bend);
                const float travel = pull * fade * std::max(upright, 1 - left * left);
                // Even upright the wrist can pass right through the shoulder. Bound
                // the extra travel by its distance so the glide vanishes at the pivot.
                const float safe = std::max(travel, std::min(1.2f * length, pull) * upright);
                glide = reach * (-safe / length);
            }
            if (core::Dot(glide, glide) > 0) shift(glide);
            result[side] = Solve(arm, chest, outward, fingers, thumbward, target, hand, true, retraction, side == 0 ? left_elbow : ElbowTurn{});
            if (result[side]) {
                result[side]->glide = glide;
                result[side]->socket_turn = turn;
                if (extending) result[side]->rider_glide = glide * rider;
            }
        } else {
            const auto reach = palm - arm.shoulder;
            const float distance = core::Length(reach);
            target = distance > kPalmAlong ? palm - reach * (kPalmAlong / distance) : palm;
            result[side] = Solve(arm, chest, outward, fingers, thumbward, target, {}, false);
        }
        if (!result[side]) continue;
        auto& ik = result[side]->ik;
        result[side]->short_by = ik.solved_wrist - target;
        result[side]->missed = core::Length(result[side]->short_by);
        if (side == 1 && supporting_firearm && ik.status == core::ArmIkStatus::Clamped) support_shift = ik.solved_wrist - target;
        ik.upper = Both(chest.carry, ik.upper, animated->shoulder);
        ik.forearm = Both(chest.carry, ik.forearm, animated->elbow);
        ik.hand = Both(chest.carry, ik.hand, animated->wrist);
    }
    return result;
}

}  // namespace ds2
