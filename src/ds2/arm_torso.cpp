#include "ds2/arm_torso.h"

#include <algorithm>
#include <cmath>

#include "core/head_sample.h"
#include "core/stance.h"

namespace ds2 {
namespace {

using core::Vec3;

std::optional<Vec3> Unit(Vec3 v) noexcept {
    const float length = core::Length(v);
    return length > 0.001f ? std::optional(v * (1 / length)) : std::nullopt;
}

struct Axes {
    Vec3 right, forward, up;
};

// `up` as it is, and `right` as near as it can be.
std::optional<Axes> Frame(Vec3 right, Vec3 up) noexcept {
    const auto z = Unit(up);
    if (!z) return {};
    const auto x = Unit(right - *z * core::Dot(right, *z));
    if (!x) return {};
    return Axes{*x, core::Cross(*z, *x), *z};
}

// No further than `most` (the sine over the cosine) from `middle`, both of length one.
Vec3 Within(Vec3 v, Vec3 middle, float most) noexcept {
    const float along = core::Dot(v, middle);
    const auto aside = v - middle * along;
    const float length = core::Length(aside);
    if (length < 0.001f || (along > 0 && length <= most * along)) return v;
    return *Unit(middle + aside * (most / length));
}

// The game does not draw the head, so from above the collar is a hole. Looking down moves the trunk back by this much
// and shows the chest instead.
constexpr float kMakeRoom = 0.13f;
// The point that the head turns about in the game's own body, and from there to the middle of the shoulder joints. The rides and
// their seats were set with it.
constexpr Vec3 kNativeNeck{0, -0.1f, 0.08f};
constexpr float kNativeDown = .15f, kNativeBehind = .02f;
constexpr float kSteepRoom = .45f;  // of it once more in a steep nod of a fitted body, which brings the eyes down to the chest

float Ramp(float value) noexcept {
    const float t = std::clamp(value, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// `sunk` is how far the head has gone down that the hips have not followed (Torso::sunk). `back` is how much the trunk leans
// away from the feet, behind the hips: on foot that is the room for a look down and not a bend.
float JacketWeight(float sunk, Vec3 lean, float back) noexcept {
    return Ramp((std::hypot(lean.z, back) - 0.50f) / 0.38f) * Ramp((0.42f - sunk) / 0.22f);
}

// Eyes higher than an upright spine can carry the shoulders shorten the way to them. Give up the height and keep how far
// the shoulders stand behind the eyes, or a taller view draws them forward again. Ease back to the plain direction for a
// head that leans well away from the hips.
Vec3 WithinReach(Vec3 target, float length) noexcept {
    const float distance = core::Length(target), aside = std::hypot(target.x, target.y);
    if (!(distance > length && aside > .001f)) return target;
    const float bare = aside * length / distance;
    const float keep = std::lerp(bare, std::min(aside, length), Ramp((.30f - aside) / .15f));
    const float scale = keep / aside;
    return {target.x * scale, target.y * scale, std::sqrt(std::max(0.f, length * length - keep * keep))};
}

// A short target near the hips still gets a full-length spine. Keep that extension behind the eyes in a deep bend.
Vec3 ClearTheEyes(Vec3 lean, Vec3 forward, Vec3 eye_from_hips, float length, float weight, float down) noexcept {
    if (weight == 0 || length < 0.001f) return lean;
    const float ahead = core::Dot(lean, forward);
    // The target can also fall just behind the hips. Extending that direction to a
    // full spine would move the shoulders far behind the head and take away the hands.
    // Leave the neck's eight centimetres of clearance, plus room over the collar at a steep angle.
    const float clearance = .08f + .02f * Ramp((down - .50f) / .35f);
    const float bound = (core::Dot(eye_from_hips, forward) - clearance) / length;
    const float limit = std::clamp(ahead, std::min(0.f, bound), std::max(0.f, bound));
    if (ahead == limit) return lean;
    // Keep the lateral component. Renormalizing it with the rise amplifies a small sideways
    // shift of the head when the spine is nearly level with the ground.
    const float keep = std::lerp(ahead, limit, weight);
    auto result = lean + forward * (keep - ahead);
    result.z = std::sqrt(lean.z * lean.z + (ahead - keep) * (ahead + keep));
    return result;
}

// The distance from hips to shoulders shortens in a deep bend. Let the chest turn about
// its own right axis, keeping both the lower spine and the chest-to-shoulder link rigid.
// Solve the two links in the plane of the bend so one side cannot roll through the other.
void BendSpine(Vec3 hips, Vec3 chest, Vec3 middle, Vec3 axis, float eyes, float bend,
               Vec3& spot, core::Quat& turn) noexcept {
    if (bend <= 0) return;
    constexpr float kDrop = .185f, kMaxAngle = 1.38f;
    const float lower = core::Length(chest - hips), upper = core::Length(middle - chest);
    const float room = std::min(kDrop, core::Length(middle - hips) - std::abs(lower - upper) - .01f);
    const float factor = bend * Ramp((spot.z - eyes + .34f) / .33f);
    const float down = std::min(room * factor, spot.z - hips.z - .05f);
    if (down <= 0) return;
    const auto target = spot - hips - Vec3{0, 0, down};
    const auto top = core::Rotate(turn, middle - chest);
    const float x = core::Dot(target, axis), across = core::Dot(top, axis);
    const auto flat = target - axis * x, from = top - axis * across;
    const float span = core::Length(flat), link = core::Length(from), side = x - across;
    if (span <= .02f || link <= .01f) return;
    // Subtract the lateral component from the squared length of the lower link.
    const float c = std::clamp((span * span + link * link - lower * lower + side * side) / (2 * span * link), -1.f, 1.f);
    const auto aim = flat * (1 / span);
    const auto line = aim * c + core::Cross(aim, axis) * std::sqrt(1 - c * c);
    const float angle = std::atan2(core::Dot(axis, core::Cross(from, line)), core::Dot(from, line));
    // Project model up into the plane of the turn. A spine leaning back has
    // more travel before it reaches the horizon than one already leaning forward.
    const auto up = core::Rotate(turn, {0, 0, 1});
    const float fixed = axis.z * core::Dot(up, axis), cosine = up.z - fixed;
    const float sine = core::Cross(axis, up).z * (angle < 0 ? -1.f : 1.f);
    const float radius = std::hypot(cosine, sine);
    const float horizon = std::atan2(sine, cosine) + std::acos(std::clamp((.025f - fixed) / std::max(.001f, radius), -1.f, 1.f));
    const float limit = std::clamp(horizon, 0.f, kMaxAngle * factor);
    const float half = .5f * std::clamp(angle, -limit, limit);
    const auto v = axis * std::sin(half);
    turn = core::Multiply({v.x, v.y, v.z, std::cos(half)}, turn);
    // If the angle had to stop early, give back height instead of shifting the torso
    // sideways into the other eye. Ease out as the lower spine becomes horizontal.
    const auto carried = core::Rotate(turn, middle - chest);
    const auto base = target - carried;
    const float rise = std::sqrt(std::max(0.f, lower * lower - base.x * base.x - base.y * base.y));
    spot.z = hips.z + std::lerp(target.z, carried.z + rise, Ramp(rise / .055f));
}

float JacketTilt(float down, float side, bool on_foot) noexcept {
    // Radians at a full nod. With the eyes at foot_eyes.h's height they already sit under the opening of the collar by a
    // few centimetres at 55 degrees, so a smaller tip closes it and the chest no longer points at the sky. TurnCollar adds
    // whatever more a head needs. The board and the vehicles keep their eyes where they were, and the original tip.
    const float kTip = on_foot ? .30f : .43f;
    return kTip * Ramp((down - .30f) / .64f) * Ramp((.95f - std::abs(side)) / .75f);
}

// How much of the open neck lies in the picture, 0 to 1. Its front edge is what hides it: a person's own eyes are
// ahead of it, and what they see looking down is the chest. While the edge stays below the picture the chest stands upright,
// because every degree that it tips brings what hangs on it nearer to the face. Shoulders farther down show the opening.
float OpeningInView(const decima::ArmPoseSample& native, const core::RigidMove& top, Vec3 eye, Vec3 look) noexcept {
    const auto left = native.joints[0].model, right = native.joints[3].model;
    const auto frame = Frame(right - left, (left + right) * .5f - native.spine->front());
    if (!native.sockets[0] || !native.sockets[1] || !frame) return 1;
    // S044 / 005 bodymarks, both looks down: the collar's front edge, from between the roots of the neck.
    const auto edge = (*native.sockets[0] + *native.sockets[1]) * .5f + frame->forward * .12f - frame->up * .025f;
    const auto way = Unit(core::Apply(top, edge) - eye);
    // The picture ends 55 degrees under its centre in the simulator and earlier in the headset.
    return way ? 1 - Ramp((std::acos(std::clamp(core::Dot(*way, look), -1.f, 1.f)) - .70f) / .40f) : 1;
}

// A long neck can leave both eyes above the open neck at a fixed tilt.
// Approximate its plane from the two named roots and hinge the upper
// jacket about its own spine joint. Leave the arms and sleeves in place.
void TurnCollar(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head,
                float part, float fitted, Torso& torso) noexcept {
    if (!native.sockets[0] || !native.sockets[1] || part <= 0) return;
    const auto look = core::Rotate(head.orientation, {0, 0, -1});
    const auto crown = core::Rotate(head.orientation, {0, 1, 0});
    // A roll about the line of sight separates the heights of the eyes, but it does not turn a
    // forward look towards a sleeve. Only rely on the crown where a vertical look loses its heading.
    const float vertical = Ramp((.25f - crown.y) / .15f);
    const auto flat = look - crown * (vertical * look.y);
    const auto forward = Unit({flat.x, 0, flat.z});
    if (!forward) return;
    float active = part * Ramp((-look.y - .25f) / .55f) * Ramp((-forward->z - .55f) / .30f);
    if (!(active > 0)) return;
    const auto left = native.joints[0].model, right = native.joints[3].model;
    const auto frame = Frame(right - left, (left + right) * .5f - native.spine->front());
    if (!frame) return;
    const auto opening = (*native.sockets[0] + *native.sockets[1]) * .5f;
    const auto chest = native.spine->back();
    const float level = core::Dot(opening - chest, frame->up);
    if (!(level > .015f && level < .24f)) return;
    auto& top = torso.spine.back();
    const auto normal = core::Rotate(top.rotation, frame->up);
    const auto front = core::Rotate(top.rotation, frame->forward);
    const auto axis = core::Rotate(top.rotation, frame->right);
    const auto model = [&](Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
    const auto center = anchor.eyes + model(head.position) + anchor.back * core::Stance::kEyeSetback;
    active *= std::lerp(1.f, OpeningInView(native, top, center, model(look)), fitted);
    if (!(active > 0)) return;
    const auto across = model(core::Rotate(head.orientation, {1, 0, 0}));
    const auto turn = [&](float angle) {
        const auto v = axis * std::sin(angle * .5f);
        return core::Quat{v.x, v.y, v.z, std::cos(angle * .5f)};
    };
    // Include a small margin for the thickness of the rim and for wide eye spacing.
    constexpr float kClear = .006f, kHalfSpan = .036f;
    // The earlier jacket tilt follows the neck. Where roll takes that tilt away, let the hinge
    // recover up to a tenth of a radian and share half the correction below the chest.
    const auto neck = look - crown * look.y;
    const auto heading = Unit({neck.x, 0, neck.z});
    const auto tip = [&](Vec3 direction) {
        return JacketTilt(-look.y, std::atan2(direction.x, -direction.z), true);
    };
    const float lost = heading ? std::clamp(tip(*forward) - tip(*heading), 0.f, .10f) : 0.f;
    const float limit_angle = 1.10f + lost;
    const auto tilt = [&](Vec3 pivot) {
        float angle = 0;
        for (const float side : {-kHalfSpan, kHalfSpan}) {
            const auto eye = center + across * side - pivot;
            const float above = core::Dot(normal, eye), ahead = core::Dot(front, eye);
            if (above <= level - kClear) continue;
            const float distance = std::hypot(above, ahead);
            const float edge = std::acos(std::clamp((level - kClear) / distance, 0.f, 1.f));
            angle = std::max(angle, edge - std::atan2(ahead, above));
        }
        return angle;
    };
    const auto pivot = core::Apply(top, chest);
    const auto required = tilt(pivot);
    if (!(required > 0)) return;
    if (!torso.clavicles) torso.clavicles = top;
    // Tipping the chest alone pulls the jacket away from the sleeves. Carry
    // the links below it in the opposite direction about the hips, then
    // compute the final angle at the new joint. Neither link changes length.
    const auto hips = native.spine->front();
    const auto limit = core::Rotate(turn(limit_angle), normal);
    const float remaining = level - kClear - core::Dot(limit, center - pivot) - kHalfSpan * std::abs(core::Dot(limit, across));
    const float travel = std::max(0.f, remaining) / std::max(.01f, core::Length(pivot - hips));
    const auto carry = turn(-active * std::min({.50f + lost * .5f, required, travel}));
    const auto swing = [&](Vec3 point) { return hips + core::Rotate(carry, point - hips); };
    for (std::size_t i = 0; i + 1 < torso.spine.size(); ++i) {
        auto& joint = torso.spine[i];
        const auto at = (*native.spine)[i];
        joint.move = swing(core::Apply(joint, at)) - at;
        joint.rotation = core::Multiply(carry, joint.rotation);
    }
    top.move = swing(pivot) - chest;
    torso.collar_turn = active * std::min(tilt(swing(pivot)), limit_angle);
    top.rotation = core::Multiply(turn(torso.collar_turn), top.rotation);
}

// The trunk with its shoulders `room` farther back for a head that looks straight down.
// How far the head is turned from where the body points, to the left, in radians. A level gaze gives it without mixing in roll.
// Near vertical, blend back to the crown-based heading before the projected gaze reverses across the pole.
float Aside(const ArmAnchor& anchor, const core::Pose& head, Vec3 ahead) noexcept {
    const auto model = [&](Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
    const auto gaze = core::Rotate(head.orientation, {0, 0, -1}), look = model(gaze);
    const float vertical = Ramp((std::abs(gaze.y) - .94f) / .055f);
    const auto facing = model(core::HeadForward(head.orientation)) * (1 - vertical) +
                        (look - model(core::Rotate(head.orientation, {0, 1, 0})) * look.z) * vertical;
    return std::atan2(core::Dot(facing, core::Cross({0, 0, 1}, ahead)), core::Dot(facing, ahead));
}

// Keep full clearance facing the collar. Looking over a sleeve, ease only the jacket back-off by half.
float OverSleeve(float aside) noexcept {
    constexpr float kSide = 1.3962634f;  // 80 degrees
    return 1.f - .5f * Ramp((std::abs(aside) - .95f) / (kSide - .95f));
}

std::optional<Torso> Stand(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head, float part,
                           float room, bool on_foot, bool jacket, float behind, float fitted, float level) noexcept {
    constexpr Vec3 kUp{0, 0, 1}, kRight{1, 0, 0};
    // A person's neck, for a body that is made to these eyes.
    const Vec3 kNeck = kNativeNeck + (kNeckFromEyes - kNativeNeck) * fitted;
    // Only a body whose hips go down too brings its shoulders lower: on a seat that holds them the trunk would fold.
    const float kDown = std::lerp(kNativeDown, kShouldersUnderNeck, fitted) + anchor.shoulders_lower * std::max(fitted, level);
    const float kBehind = kNativeBehind * (1 - fitted);
    // A head turns this far, in radians, before the chest follows, so the shoulder shows to the side. Where the game's body turns
    // with the camera, as on foot, the waist's limit below (kTurn) takes the chest along first, at about 60 degrees.
    constexpr float kLookAside = 1.4f;
    constexpr float kTurn = 1.7f, kLean = 12.0f;  // the chest goes up to 60 degrees around the hips and 85 over
    const auto& joints = *native.spine;
    const auto& foot = joints.front();
    const auto& chest = joints.back();
    const auto left = native.joints[0].model, right = native.joints[3].model, middle = left * 0.5f + right * 0.5f;

    const auto model = [&](Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
    const auto turned = [&](Vec3 v) { return model(core::Rotate(head.orientation, v)); };
    const auto look = turned({0, 0, -1});
    const auto ahead = Unit(core::Cross(kUp, Vec3{anchor.right.x, anchor.right.y, 0}));
    if (!ahead) return {};
    const float aside = Aside(anchor, head, *ahead);
    const float turn = aside - std::clamp(aside, -kLookAside, kLookAside);
    const auto along = core::Rotate({0, 0, std::sin(turn / 2), std::cos(turn / 2)}, core::Cross(*ahead, kUp));
    const auto across = Within(along, kRight, kTurn), forward = core::Cross(kUp, across);
    // The neck path still uses zero room, leaving the arms and their targets alone.
    if (room > 0 && native.map.clavicles[0] >= 0 && native.map.clavicles[1] >= 0) room *= OverSleeve(aside);
    const auto placed = anchor.eyes + model(head.position), neck = turned(kNeck);
    const float length = core::Length(middle - foot);
    // By a thirty-degree downward look a shallow forward reach can already put one
    // eye behind the collar. Begin easing before the game's crouch animation catches up.
    // Measure the drop at the neck so a nod in place cannot shorten the reach of a still hand.
    const float drop = kNeck.y - core::Dot(neck, anchor.up) - head.position.y;
    // Of that drop only what the hips have not followed is a bend. An upright spine reaches `foot + length`, and the shoulders
    // are to be under the neck by kDown: what the target lies under that has to be folded. A player who squats with the
    // knees, or a stick crouch, takes the hips down with the head, and the chest is as upright as when standing.
    // Without it the jacket stopped turning from the eyes in a squat and the inside of the body showed.
    // The hips of a fitted body already stand where a straight trunk reaches the neck, leaning or not (LiftBody). It folds only
    // when they cannot go any lower.
    const auto drawn = placed + anchor.back * core::Stance::kEyeSetback;
    const auto lead = drawn + neck - foot - forward * (room * (std::max(0.f, -look.z) + kSteepRoom * SteepNod(-look.z)));
    const float reach = std::lerp(length, std::sqrt(std::max(0.f, length * length - lead.x * lead.x - lead.y * lead.y)), fitted);
    const float sunk = on_foot ? std::clamp(foot.z + reach + kDown - (placed + neck).z, 0.f, std::max(0.f, drop)) : 0.f;
    const float followed = on_foot ? std::max(0.f, drop) - sunk : 0.f;
    // The jacket weighs the raw drop of the head, less what the hips followed.
    const float hung = std::max(0.f, -head.position.y - followed);
    // The target used to lie 12 cm higher than the spine could reach, so the first 12 cm of any drop cost nothing and the
    // fold was spread over .26 m of it. Now that the view is in reach it starts at once and takes a little less of it.
    const float lowered = Ramp((-look.z - .12f) / .36f), bend = on_foot ? Ramp(sunk / .22f) * lowered : 0.f;
    // Stance::Place holds the head this far ahead of the eyes that are drawn (Stance::OverTheBody). The neck of a player
    // on foot hangs from the drawn ones, or the shoulders come to stand straight under the eyes instead of behind them.
    // A bend, or a lean well ahead of the feet, takes the neck back to that head before the spine folds: ClearTheEyes holds
    // the shoulders there.
    // The feet of a fitted body carry it through a lean.
    const float over_feet = std::lerp(Ramp((.22f - core::Dot(drawn + neck - foot, *ahead)) / .20f), 1.f, fitted) * (1 - Ramp(sunk / .14f) * lowered);
    const auto head_at = placed + (drawn - placed) * (over_feet * behind);
    const auto shoulders = head_at + neck - kUp * kDown -
                           forward * (kBehind + room * (std::max(0.0f, -look.z) + kSteepRoom * SteepNod(-look.z) * fitted));

    // At full bend a low head can put the target below the hips. Leave the spine its minimum vertical rise even
    // directly over the hips, where normalizing a nearly vertical downward target would flip the chest around.
    auto target = shoulders - foot;
    const float floor = std::max(length, std::hypot(target.x, target.y)) / kLean;
    // A centimetre of head travel can otherwise swing the whole torso by several centimetres
    // at the transition to the minimum rise. Round that corner with matching slopes at both ends.
    constexpr float kEase = .075f;
    if (on_foot && std::abs(target.z - floor) < kEase) {
        const float span = target.z - floor + kEase;
        target.z = floor + span * span / (4 * kEase);
    } else target.z = std::max(target.z, floor);
    // The arms (no jacket) keep the plain direction: under a tall view their hands need all of the reach.
    const auto over = Unit(jacket ? target + (WithinReach(target, length) - target) * behind : target);
    // A trunk that is thrown to one side keeps its shoulders level by bending the spine. Stood upright as a whole it would tip them
    // by as much, so a rider who is held there turns his chest by the line of the shoulders.
    const auto line = right - left, rises = middle - foot;
    const auto now = Frame(line, rises - line * (level * core::Dot(rises, line) / std::max(core::Dot(line, line), .0001f)));
    if (!over || !now) return {};
    auto lean = ClearTheEyes(*over, forward, drawn - foot, length, bend, -look.z);
    if (bend > 0) {
        // A turn of the neck close to the waist must not swing the opposite shoulder across the midline.
        const float side = core::Dot(lean, across);
        const float room_side = (std::abs(head.position.x) + core::Stance::kEyeSetback) / std::max(length, .01f);
        const float limit = std::min(.55f, room_side);
        const float keep = std::lerp(side, std::clamp(side, -limit, limit), bend);
        lean = lean + across * (keep - side);
        lean.z = std::sqrt(lean.z * lean.z + (side - keep) * (side + keep));
    }
    const auto then = Frame(across, lean);
    if (!then) return {};
    // The joints below the chest turn halfway, and lean to bring the shoulders over their spot.
    auto whole = core::Multiply(core::FromAxes(then->right, then->forward, then->up),
                                core::Conjugate(core::FromAxes(now->right, now->forward, now->up)));
    auto spot = foot + lean * length;
    BendSpine(foot, chest, middle, then->right, head_at.z, bend, spot, whole);
    const auto half = core::Between({}, whole, 0.5f);
    const auto below = core::Multiply(core::RotationBetween(core::Rotate(half, chest - foot), spot - core::Rotate(whole, middle - chest) - foot), half);
    Torso torso{{}, {}, then->right, then->forward, then->up};
    torso.bend = part * bend;
    torso.sunk = hung;
    auto at = foot;
    for (std::size_t i = 0; i < joints.size(); ++i) {
        const auto joint = core::Between({}, i + 1 < joints.size() ? below : whole, part);
        torso.spine[i] = {joint, joints[i], at - joints[i]};
        if (i + 1 < joints.size()) at = at + core::Rotate(joint, joints[i + 1] - joints[i]);
    }
    // Through the open neck the player can still see the floor. Tip only the top joint around its own centre
    // to show the front of the jacket. Ease out before looking at a sleeve or bending over to pick something up.
    if (jacket && native.map.clavicles[0] >= 0 && native.map.clavicles[1] >= 0) {
        const float seen = std::lerp(1.f, OpeningInView(native, torso.spine.back(), drawn, look), fitted);
        const float angle = JacketTilt(-look.z, aside, on_foot) * seen * part *
                            JacketWeight(hung, lean, on_foot ? std::min(0.f, core::Dot(lean, forward)) : 0.f);
        if (angle > 0) {
            torso.clavicles = torso.spine.back();
            const auto axis = across * std::sin(angle * 0.5f);
            auto& top = torso.spine.back().rotation;
            top = core::Multiply({axis.x, axis.y, axis.z, std::cos(angle * 0.5f)}, top);
            // Let the sleeves follow a little. The whole turn pulls the cuffs over the palms.
            torso.clavicles->rotation = core::Between(torso.clavicles->rotation, top, 0.35f);
        }
    }
    return torso;
}

}  // namespace

bool OnShoulders(const decima::ArmPoseSample& native, const ArmAnchor& anchor, float reach) noexcept {
    // The game's own pick-up bends the animation half a metre under eyes that stay, for a moment; a camera in third person
    // is two and a half metres away.
    return core::Length(anchor.eyes - (native.joints[0].model * 0.5f + native.joints[3].model * 0.5f)) < reach;
}

std::optional<Torso> StandUnderHead(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head,
                                    float part, ArmView view, std::optional<float> behind, float fitted, float level) noexcept {
    if (!native.spine || !OnShoulders(native, anchor)) return {};
    const bool on_foot = view == ArmView::OnFoot;
    const float hangs = behind.value_or(on_foot ? 1.f : 0.f);
    auto torso = Stand(native, anchor, head, part, kMakeRoom, on_foot, true, hangs, fitted, level);
    if (!torso) return {};
    // When the head approaches the hips two different targets for the same short spine
    // can point in opposite directions. Give the sleeves and the chest a common target
    // as the room for a separate jacket movement runs out.
    const bool named = native.map.clavicles[0] >= 0 && native.map.clavicles[1] >= 0;
    const auto weight = [on_foot](const Torso& t) {
        return JacketWeight(t.sunk, t.up, on_foot ? std::min(0.f, core::Dot(t.up, core::Cross({0, 0, 1}, t.right))) : 0.f);
    };
    const float upright = weight(*torso);
    const float room = on_foot && named ? kMakeRoom * (1 - upright) : 0;
    const auto neck = room < kMakeRoom ? Stand(native, anchor, head, part, room, on_foot, false, hangs, fitted, level) : torso;
    if (!neck) return {};
    // A nod alone tips only the jacket. The arms remain on the untipped shoulders.
    torso->shoulders = neck->spine.back();
    // Even a sideways glance moves the collar back. Share that displacement across the two shoulder
    // joints instead of stretching the whole sleeve from its socket to an arm that did not move.
    if (named) {
        auto sleeve = torso->clavicles.value_or(torso->spine.back());
        const auto& arm = torso->shoulders;
        const auto gap = [&](Vec3 at) { return core::Length(core::Apply(sleeve, at) - core::Apply(arm, at)); };
        const float distance = std::max(gap(native.joints[0].model), gap(native.joints[3].model));
        constexpr float kSlack = .03f;  // metres a sleeve can follow the jacket without adjusting its socket
        if (on_foot) torso->shoulder_weight = part * weight(*neck);
        // On foot the targets already converge in a bend. Do not fade the sleeve a second time.
        const float follow = on_foot ? 1.f : upright;
        if (distance > kSlack && follow > 0) {
            const float share = follow * std::min(2.f / 3, 1 - kSlack / distance);
            sleeve.rotation = core::Between(sleeve.rotation, arm.rotation, share);
            sleeve.move = sleeve.move + (arm.move - sleeve.move) * share;
            torso->clavicles = sleeve;
        }
    }
    if (view == ArmView::Board) {
        if (named) torso->rider_weight = part;
        // The rider can lean away from a still controller. Keep the wrist target in the same frame as on entry,
        // while the visible shoulders and sleeves follow the actual head.
        const core::Pose rest_head{head.orientation, {0, 0, -core::Stance::kEyeSetback}};
        if (core::Length(head.position - rest_head.position) > .001f) {
            if (const auto rest = Stand(native, anchor, rest_head, part, 0, false, false, 0, 0, level)) {
                const auto middle = (native.joints[0].model + native.joints[3].model) * .5f;
                torso->board_grip_center = core::Apply(rest->spine.back(), middle);
            }
        }
    }
    // On the board a second upper-spine turn lowered the native camera during a nod
    // (S045 / 008-010). Keep the original jacket tilt and live riding height.
    if (named && on_foot) TurnCollar(native, anchor, head, part * upright * (1 - torso->bend), fitted, *torso);
    torso->right = neck->right;
    torso->forward = neck->forward;
    torso->up = neck->up;
    return torso;
}

float SteepNod(float down) noexcept { return Ramp((down - .70f) / .25f); }

float RidersShoulders(const ArmAnchor& anchor, const core::Pose& head) noexcept {
    const auto at = head.position + core::Rotate(head.orientation, kNativeNeck);
    return anchor.eyes.z + anchor.right.z * at.x + anchor.up.z * at.y + anchor.back.z * at.z - kNativeDown - anchor.shoulders_lower;
}

float RoomToLookDown(const ArmAnchor& anchor, const core::Pose& head) noexcept {
    const auto ahead = Unit(core::Cross(Vec3{0, 0, 1}, Vec3{anchor.right.x, anchor.right.y, 0}));
    if (!ahead) return 0;
    const auto gaze = core::Rotate(head.orientation, {0, 0, -1});
    const float down = -(anchor.right.z * gaze.x + anchor.up.z * gaze.y + anchor.back.z * gaze.z);
    return kMakeRoom * (std::max(0.f, down) + kSteepRoom * SteepNod(down)) * OverSleeve(Aside(anchor, head, *ahead));
}

}  // namespace ds2
