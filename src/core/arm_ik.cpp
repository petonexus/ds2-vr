#include "core/arm_ik.h"

#include <cmath>

namespace core {
namespace {

constexpr float kEpsilon = 1e-6f;
constexpr float kPi = 3.14159265f;

Vec3 Normalize(Vec3 v) {
    const float length = Length(v);
    return length > kEpsilon ? v * (1.0f / length) : Vec3{};
}
bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool Finite(Quat q) { return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w); }

Quat AxisAngle(Vec3 axis, float angle) {
    const Vec3 a = Normalize(axis) * std::sin(angle * 0.5f);
    return {a.x, a.y, a.z, std::cos(angle * 0.5f)};
}
Vec3 AnyPerpendicular(Vec3 v) {
    const Vec3 axis = std::fabs(v.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return Normalize(Cross(v, axis));
}

// Of how many arm lengths the arm has to be for a target `distance` of them from the shoulder. It starts to leave the shoulder
// shortly before it is straight. One that first locked straight and then left would throw its elbow in on the last centimetre.
float Needed(float distance, float farthest) {
    constexpr float kSoft = 0.04f;  // two centimetres of a real arm: an elbow then moves less than twice as fast as the hand
    const float soon = distance - 1 + kSoft;
    const float needed = soon >= 2 * kSoft ? distance : soon > 0 ? 1 + soon * soon / (4 * kSoft) : 1;
    return std::fmax(1.0f, std::fmin(needed, farthest));
}

RigidMove MoveAbout(Quat rotation, Vec3 pivot, Vec3 move) { return {rotation, pivot, move}; }

}  // namespace

Quat RotationBetween(Vec3 from, Vec3 to) {
    from = Normalize(from);
    to = Normalize(to);
    const float d = Dot(from, to);
    if (d > 1.0f - 1e-7f) return {};
    if (d < -1.0f + 1e-7f) return AxisAngle(AnyPerpendicular(from), kPi);
    const Vec3 axis = Cross(from, to);
    return AxisAngle(axis, std::atan2(Length(axis), d));
}

Vec3 Apply(const RigidMove& move, Vec3 point) {
    return Rotate(move.rotation, point - move.pivot) + move.pivot + move.move;
}

ArmIkResult SolveArmIk(const ArmIkInput& in) {
    ArmIkResult result;
    result.solved_shoulder = in.shoulder;
    result.solved_elbow = in.elbow;
    result.solved_wrist = in.wrist;
    if (!Finite(in.shoulder) || !Finite(in.elbow) || !Finite(in.wrist) || !Finite(in.target_wrist) ||
        !Finite(in.pole) || !Finite(in.target_hand) || !Finite(in.current_hand) || !std::isfinite(in.farthest)) {
        return result;
    }
    const float upper = Length(in.elbow - in.shoulder);
    const float fore = Length(in.wrist - in.elbow);
    if (upper < 1e-4f || fore < 1e-4f) return result;

    const Vec3 reach = in.target_wrist - in.shoulder;
    float distance = Length(reach);
    const float whole = upper + fore;
    const float needed = Needed(distance / whole, in.farthest);
    const bool comes_to_it = needed > 1 && distance <= whole * in.farthest;
    const float max_reach = whole * needed * 0.9999f;
    const float min_reach = std::fabs(upper - fore) * 1.0001f + 1e-4f;
    Vec3 axis = distance > kEpsilon ? reach * (1.0f / distance) : Normalize(in.wrist - in.shoulder);
    // With the wrist and the target both at the shoulder, preserve the native elbow's bend.
    if (Length(axis) == 0) axis = AnyPerpendicular(Normalize(in.elbow - in.shoulder));
    ArmIkStatus status = ArmIkStatus::Ok;
    if (distance > max_reach && !comes_to_it) {
        distance = max_reach;
        status = ArmIkStatus::Clamped;
    } else if (distance < min_reach) {
        distance = min_reach;
        status = ArmIkStatus::Clamped;
    }
    const Vec3 wrist_new = in.shoulder + axis * distance;
    // The picture of an arm that could be drawn longer, brought back to its own size about the wrist: every direction stays.
    distance /= needed;
    const Vec3 shoulder_new = needed > 1 ? wrist_new - axis * distance : in.shoulder;

    // The elbow bends toward the pole: the part of (pole - shoulder) across the axis. With no such part the elbow keeps
    // its current side, and with none of that either, any side will do.
    Vec3 bend = in.pole - in.shoulder;
    bend = bend - axis * Dot(bend, axis);
    if (Length(bend) < 1e-4f) {
        bend = in.elbow - in.shoulder;
        bend = bend - axis * Dot(bend, axis);
    }
    bend = Length(bend) < 1e-4f ? AnyPerpendicular(axis) : Normalize(bend);

    // The law of cosines: how far along the axis the elbow's foot is, and how high the elbow stands above the axis.
    const float along = (upper * upper - fore * fore + distance * distance) / (2.0f * distance);
    const float height = std::sqrt(std::fmax(0.0f, upper * upper - along * along));
    const Vec3 elbow_new = shoulder_new + axis * along + bend * height;

    // The upper arm turns about the shoulder, and goes along with it. The forearm first turns with it, then onto the new direction, about the
    // old elbow, and the move brings that elbow to the new one.
    const Quat r_upper = RotationBetween(in.elbow - in.shoulder, elbow_new - shoulder_new);
    const Vec3 fore_after_upper = Rotate(r_upper, in.wrist - in.elbow);
    const Quat r_fore = Multiply(RotationBetween(fore_after_upper, wrist_new - elbow_new), r_upper);
    const Quat r_hand = in.drive_hand ? Multiply(in.target_hand, Conjugate(in.current_hand)) : r_fore;

    result.upper = MoveAbout(r_upper, in.shoulder, shoulder_new - in.shoulder);
    result.forearm = MoveAbout(r_fore, in.elbow, elbow_new - in.elbow);
    result.hand = MoveAbout(r_hand, in.wrist, wrist_new - in.wrist);
    result.solved_shoulder = shoulder_new;
    result.solved_elbow = elbow_new;
    result.solved_wrist = wrist_new;
    result.status = status;
    return result;
}

}  // namespace core
