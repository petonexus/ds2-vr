#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <memory>
#include <optional>

#include "core/arm_ik.h"
#include "core/pose.h"
#include "decima/finger_pose.h"
#include "decima/signatures.h"

namespace decima {

// Completes the pose of one model. The rest of the game, the renderer included, takes the pose right after it returns.
using SkinnedModelEvaluate = void(void* model, float seconds);
inline constexpr Signature kSkinnedModelEvaluate{
    "SkinnedModelEvaluate", "40 55 41 56 41 57 48 81 EC B0 01 00 00"};

struct ArmPoseTables {
    std::uintptr_t model, player, skeleton;
};

// The body in the world. Model space has X to the right, Y forward and Z up, in metres.
struct BodyFrame {
    std::array<double, 3> position;
    core::Vec3 right, forward, up;
    core::Vec3 Point(const std::array<double, 3>& world) const noexcept;
    core::Vec3 Direction(core::Vec3 world) const noexcept;
};

using FingerJoints = PerFingerJoint<std::int16_t>;
inline constexpr FingerJoints kNoFingers = [] {
    FingerJoints none;
    for (auto& finger : none) finger.fill(-1);
    return none;
}();

inline constexpr std::size_t kSpineJoints = 4;

struct ArmJointMap {
    std::uint32_t layout;
    std::int32_t joint_count;
    // Left shoulder, elbow, wrist, then right shoulder, elbow, wrist.
    std::array<std::int16_t, 6> indices;
    // Left, right. Without fingers where the skeleton does not name every joint of that hand.
    std::array<FingerJoints, 2> fingers{kNoFingers, kNoFingers};
    // From above the hips to the chest that carries both shoulders, or -1 when the skeleton does not name them.
    std::array<std::int16_t, kSpineJoints> spine{-1, -1, -1, -1};
    std::array<std::int16_t, 2> clavicles{-1, -1};  // the named joints between the chest and the upper arms
    // What carries the trunk and both legs, then thigh, shin and foot, left and right. All of them, or -1.
    std::int16_t hips = -1;
    std::array<std::array<std::int16_t, 3>, 2> legs{{{-1, -1, -1}, {-1, -1, -1}}};
    std::array<std::int16_t, 2> toes{-1, -1};  // where they leave each foot, or -1
};

struct ArmJointPoint {
    core::Vec3 from_local, model;
    float difference;
};

struct ArmPoseSample {
    ArmJointMap map;
    std::array<ArmJointPoint, 6> joints;
    struct Hand {
        core::Vec3 index, middle, little;  // where these fingers leave the hand
        std::array<ArmJointPoint, kFingers> tips;  // the last joint of each
    };
    std::array<std::optional<Hand>, 2> hands;
    std::optional<std::array<core::Vec3, kSpineJoints>> spine;
    std::array<std::optional<core::Vec3>, 2> sockets{};  // named clavicle roots in the same pose as the arms
    struct Legs {
        core::Vec3 hips;
        std::array<std::array<core::Vec3, 3>, 2> joints;  // left, right: where the thigh, the shin and the foot begin
        std::array<std::optional<core::Vec3>, 2> toes{};
    };
    std::optional<Legs> legs;
};

enum class ArmRead { OtherModel, Unavailable, NoArmChain, Sampled };

std::optional<ArmPoseTables> ResolveArmPoseTables(const void* signature_match) noexcept;
// The steered camera can identify its own player. Without one, inspect every candidate.
bool IsPrimaryArmModel(const void* model, const ArmPoseTables& tables, const void* player = nullptr) noexcept;
// The entity that this model belongs to, or zero when it is not the player.
std::uintptr_t PlayerOf(const void* model, const ArmPoseTables& tables) noexcept;
std::optional<BodyFrame> ReadBodyFrame(const void* model, const ArmPoseTables& tables) noexcept;
std::optional<BodyFrame> ReadEntityFrame(const void* entity) noexcept;  // of any entity, which the caller has checked
std::optional<BodyFrame> ReadWorldFrame(std::uintptr_t address) noexcept;  // a WorldTransform, including helper results

inline constexpr std::size_t kMaxJoints = 1024;
using JointSet = std::bitset<kMaxJoints>;
struct HandJoints {
    std::size_t count = 0;  // of the whole skeleton
    // Left, right: every joint from the elbow down, every one from the clavicle down, and the named finger joints.
    std::array<JointSet, 2> forearm{}, arm{}, fingers{};
};
// By the joint names of this skeleton. A piece of clothing can bring one of its own, with fewer joints: the arm then starts at
// the first joint it has. Nothing unless it names a wrist.
std::optional<HandJoints> ReadHandJoints(std::uintptr_t skeleton, std::uintptr_t skeleton_table) noexcept;
struct HeadJoints {
    int head = -1;       // the joint that carries it
    JointSet all, neck;  // what hangs from the head, itself included, and the same with the neck, up to the chest
};
// By the joint names of this skeleton, which can be that of a face or of a hat. Nothing without a head.
std::optional<HeadJoints> ReadHeadJoints(std::uintptr_t skeleton, std::uintptr_t skeleton_table) noexcept;
using JointId = std::array<std::uint64_t, 2>;
std::optional<std::size_t> FindJoint(std::uintptr_t skeleton, std::uintptr_t skeleton_table, const JointId& id) noexcept;

// The model that carries the arms of a player whom the caller has checked.
std::uintptr_t PlayerModel(std::uintptr_t player) noexcept;
// The skeleton of a SkinnedModel's current pose, or 0. The caller has checked the model's table, here and below.
std::uintptr_t ModelSkeleton(std::uintptr_t model) noexcept;
// Where a joint of a SkinnedModel is in it by its current pose, by number or by name.
std::optional<core::Pose> ReadModelJoint(std::uintptr_t model, int joint) noexcept;
std::optional<core::Pose> ReadModelJoint(std::uintptr_t model, std::uintptr_t skeleton_table, const JointId& id) noexcept;

struct ArmMove {
    static constexpr float kMaximumGlide = .05f;  // metres
    static constexpr float kLeverGlide = .12f;  // the right arm, on the truck's lever, as the cab leans away from the driver
    static constexpr float kFarthestGlide = .65f;  // any arm that goes after a hand out of its reach
    static constexpr float kMaximumTurn = .40f;  // radians about the root of a clavicle
    core::ArmIkResult ik;  // in model space
    std::optional<PerFingerJoint<core::Quat>> fingers;  // from FingersAt; without them the fingers keep their animation
    float own = 1;  // how much of these fingers to take, and how little of the animation's, from 0 to 1
    float trigger = 0;  // right index travel on a firearm, from 0 (native grip) to 1
    core::Vec3 shoulder_glide{};  // the extra shoulder travel used by IK at the edge of reach
    std::optional<core::Quat> socket_turn{};
};
// Each part from where the animation has it. A joint may leave the end of the one above it: that part is then drawn longer.
struct LowerMoves {
    core::RigidMove hips;
    std::array<std::array<core::RigidMove, 3>, 2> legs;  // left, right: thigh, shin and foot
};
struct BodyMoves {
    std::array<std::optional<ArmMove>, 2> arms;  // left, right
    std::optional<LowerMoves> lower;
    std::optional<std::array<core::RigidMove, kSpineJoints>> spine;
    std::optional<core::RigidMove> clavicles;  // how far the sleeves follow the jacket
};
// A single evaluator serializes these calls. Only the storage is reused. Each call takes a new snapshot of the pose.
class ArmPoses {
public:
    ArmPoses() noexcept;
    ~ArmPoses();
    // Call synchronously after SkinnedModelEvaluate returns. cache contains copied topology indices only.
    ArmRead ReadPlayerArms(const void* model, const ArmPoseTables& tables, std::optional<ArmJointMap>& cache,
                           std::optional<ArmPoseSample>& sample) noexcept;
    // Call right after ReadPlayerArms on the same model. Each move takes its part from where the animation has it, with its
    // twist joints, the fingers and whatever else hangs from it, in local and model space. An arm whose joints end up farther
    // apart is drawn longer between them, and its hand keeps its size. A part without one keeps its
    // animation, or goes along with the part that carries it. The next native update starts from the animation again.
    bool PosePlayerBody(const void* model, const ArmPoseTables& tables, const ArmJointMap& map, const BodyMoves& moves) noexcept;

private:
    struct Copy;
    std::unique_ptr<Copy> copy_;
    Copy* Storage() noexcept;
};

}  // namespace decima
