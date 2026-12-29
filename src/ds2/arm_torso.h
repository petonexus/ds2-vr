// The trunk of the player's body under the tracked head.
#pragma once

#include <array>
#include <optional>

#include "core/arm_ik.h"
#include "decima/arm_pose.h"

namespace ds2 {

// Of a person, in the axes of the head and from between the eyes. The head turns about a point 8.5 cm under them and 10.7 cm
// behind (161 nods of the player's session S026). The middle of the shoulder joints lies 25 cm under level eyes.
inline constexpr core::Vec3 kNeckFromEyes{0, -.085f, .107f};
inline constexpr float kNeckBehindEyes = kNeckFromEyes.z, kShouldersUnderNeck = .165f;
inline constexpr float kShouldersUnderEyes = kShouldersUnderNeck - kNeckFromEyes.y;

enum class ArmView { OnFoot, Board, Vehicle, Cab };  // Cab: the truck's and the motorcycle's own view, once the game has it

// The native first-person eyes in model space. The session measures both hands from the neutral head with the same axes.
struct ArmAnchor {
    core::Vec3 eyes, right, up, back;
    float shoulders_lower = 0;  // metres that the player wants his shoulders under the place that a person has them in (FitKey::ShouldersLower)
    // A point of the model as the session says a grip.
    core::Vec3 FromEyes(core::Vec3 point) const {
        const auto at = point - eyes;
        return {core::Dot(at, right), core::Dot(at, up), core::Dot(at, back)};
    }
};

// Whether these eyes can belong to this body. In third person the camera is farther from the shoulders than a head can be.
bool OnShoulders(const decima::ArmPoseSample& native, const ArmAnchor& anchor, float reach = 1.2f) noexcept;
// For a rider before he is held under his eyes: a deep bend took him to 1.2 m (S046 / 023), and letting go there threw
// his body out of the view for a moment.
inline constexpr float kRiderReach = 1.6f;

struct Torso {
    // Where each joint of the spine goes, from the hips up. The last one carries the chest, both shoulders and the neck.
    std::array<core::RigidMove, decima::kSpineJoints> spine;
    // Where the arms take their shoulders, with the axes that go along: the chest as the neck would carry it, without the
    // room that the collar needs. A hand then asks the same of the arm wherever the head looks.
    core::RigidMove shoulders;
    core::Vec3 right, forward, up;
    std::optional<core::RigidMove> clavicles;  // the jacket tips back without pulling the sleeves over the hands
    float shoulder_weight = 0;  // how far a raised hand may draw its shoulder back on foot
    float bend = 0;             // how much of a physical forward bend the trunk has taken
    float sunk = 0;             // metres that the head is down in the room, less those that the hips have followed
    float collar_turn = 0;      // additional jacket angle about the upper spine in radians
    float rider_weight = 0;     // a board rider lifting a hand above the eyes
    std::optional<core::Vec3> board_grip_center;  // resting shoulder midpoint, before the headset translates
};

// Turns the animated trunk so that the shoulders lie where the player's own are, under the tracked head. The chest also
// moves back while the head looks down, because the game does not draw the head and the collar would be a hole. `head` is
// in the axes of the anchor and from its eyes. `part` is how much of it to do, from 0 to 1. Nothing without a named spine
// or with eyes that are not on these shoulders. `behind` is how far the neck hangs from the drawn eyes, 0 to 1: all of it on
// foot and none on a ride, unless the caller is easing from one to the other. `fitted` is how much of a body made to these eyes
// the pose has (LiftBody in body_lift.h), 0 to 1. Its chest stands upright under the eyes. The game's own body ends too far
// below them, so its jacket tips back instead, to keep the open neck out of the picture. `level` is how much of a rider who is held
// upright the pose has (ds2/board_calm.h), 0 to 1: his shoulders are level however the game bends his spine.
std::optional<Torso> StandUnderHead(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head,
                                    float part, ArmView view = ArmView::OnFoot,
                                    std::optional<float> behind = {}, float fitted = 0, float level = 0) noexcept;

// The last part of a nod, 0 to 1. `down` is the sine of the look's angle under the horizon.
float SteepNod(float down) noexcept;
// How far the chest goes back for that look, in metres. A body that can move its hips takes them along, and stays upright.
float RoomToLookDown(const ArmAnchor& anchor, const core::Pose& head) noexcept;

// How high StandUnderHead wants the middle of a rider's shoulder joints, in the model.
float RidersShoulders(const ArmAnchor& anchor, const core::Pose& head) noexcept;

}  // namespace ds2
