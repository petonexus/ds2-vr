#include "decima/arm_pose.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm pose: %s\n", why);
    std::exit(1);
}

template <std::size_t N>
void Put(std::array<std::byte, N>& data, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= N, "the fixture owns the field");
    std::memcpy(data.data() + offset, &value, sizeof value);
}

struct Fixture {
    ArmPoses poses;
    ArmPoseTables tables{0x100, 0x200, 0x300};
    std::array<std::byte, 0x240> model{};
    std::array<std::byte, 0x130> player{};
    std::array<std::byte, 0x88> skeleton{};
    static constexpr int kCount = 8;
    std::array<std::byte, 0x20 * kCount> joints{};
    std::array<std::byte, 0x30 * kCount> local{}, converted{};
    std::optional<ArmJointMap> map;
    std::optional<ArmPoseSample> sample;

    Fixture() {
        Put(model, 0, tables.model);
        Put(model, 0x48, player.data());
        Put(model, 0x230, std::int32_t{1});
        const std::size_t slot = 0xD0 + 0xB0;
        Put(model, slot + 0x20, skeleton.data());
        Put(model, slot + 0x28, std::int32_t{3});
        Put(model, slot + 0x30, local.data());
        Put(model, slot + 0x38, local.data() + local.size());
        Put(model, slot + 0x40, converted.data());
        Put(model, slot + 0x48, converted.data() + converted.size());
        Put(player, 0, tables.player);
        Put(player, 0xC8, model.data());
        Put(skeleton, 0, tables.skeleton);
        Put(skeleton, 0x30, std::int32_t{kCount});
        Put(skeleton, 0x34, std::int32_t{kCount});
        Put(skeleton, 0x38, joints.data());
        Put(skeleton, 0x80, std::uint32_t{12345});

        // A translated and rotated root with nonuniform scale, with a twist joint interleaved on the left.
        const char* names[kCount]{"Root", "L Upper Arm", "l_upperarm_twist", "ForeArm_L", "left_hand",
                                  "RightUpperArm", "r_ForeArm", "hand.r"};
        const std::int16_t parents[kCount]{-1, 0, 1, 2, 3, 0, 5, 6};
        const core::Vec3 centres[kCount]{{10, 20, 30}, {10, 18, 30}, {10, 18, 30}, {9, 18, 30}, {8, 18, 30},
                                        {10, 22, 30}, {9, 22, 30}, {8, 22, 30}};
        for (int i = 0; i < kCount; ++i) {
            const std::size_t joint = static_cast<std::size_t>(i);
            Put(joints, joint * 0x20 + 0x10, names[i]);
            Put(joints, joint * 0x20 + 0x1C, parents[i]);
            constexpr float q = 0.70710678f;
            core::Vec3 offset{0, 1, 0};
            if (i == 2) offset = {};
            if (i == 1 || i == 5) offset = {i == 1 ? -1.f : 1.f, 0, 0};
            Put(local, joint * 0x30, i == 0 ? core::Quat{0, 0, q, q} : core::Quat{});
            Put(local, joint * 0x30 + 0x10, i == 0 ? centres[0] : offset);
            Put(local, joint * 0x30 + 0x20, i == 0 ? core::Vec3{2, 1, 1} : core::Vec3{1, 1, 1});
            Put(converted, joint * 0x30, std::array<float, 12>{0, -1, 0, centres[i].x, 2, 0, 0, centres[i].y,
                                                             0, 0, 1, centres[i].z});
        }
    }

    ArmRead Read() { return poses.ReadPlayerArms(model.data(), tables, map, sample); }
};

template <class T, std::size_t N>
T Get(const std::array<std::byte, N>& data, std::size_t offset) {
    T value;
    std::memcpy(&value, data.data() + offset, sizeof value);
    return value;
}

// The fixture without scale, so that a rotation written in local space composes to the same model pose.
struct Posed : Fixture {
    Posed() {
        const core::Vec3 centres[kCount]{{10, 20, 30}, {10, 19, 30}, {10, 19, 30}, {9, 19, 30}, {8, 19, 30},
                                        {10, 21, 30}, {9, 21, 30}, {8, 21, 30}};
        Put(local, 0x20, core::Vec3{1, 1, 1});
        for (int i = 0; i < kCount; ++i)
            Put(converted, static_cast<std::size_t>(i) * 0x30,
                std::array<float, 12>{0, -1, 0, centres[i].x, 1, 0, 0, centres[i].y, 0, 0, 1, centres[i].z});
    }
    core::Vec3 Point(int joint) const {
        const auto m = Get<std::array<float, 12>>(converted, static_cast<std::size_t>(joint) * 0x30);
        return {m[3], m[7], m[11]};
    }
};

void PosesOneArm() {
    Posed f;
    Check(f.Read() == ArmRead::Sampled, "sample the fixture before posing it");
    const auto joint = [&](std::size_t i) { return f.sample->joints[i].model; };
    const core::Vec3 target{8.8f, 18.3f, 30.6f};
    const auto solved = core::SolveArmIk({joint(0), joint(1), joint(2), target, {9, 19, 31}, false, {}, {}});
    Check(solved.status == core::ArmIkStatus::Ok, "the target is within reach");
    const auto local = f.local, converted = f.converted;
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{solved, {}}, std::nullopt}, {}}), "write the solved left arm");
    const auto same = [](core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 0.0005f; };
    Check(same(f.Point(1), joint(0)) && same(f.Point(3), solved.solved_elbow) && same(f.Point(4), target),
          "the shoulder stays, and the elbow and wrist reach the solution");
    const auto upper = Get<std::array<float, 12>>(f.converted, 1 * 0x30), twist = Get<std::array<float, 12>>(f.converted, 2 * 0x30);
    Check(upper == twist && upper != Get<std::array<float, 12>>(converted, 1 * 0x30), "the twist joint turns with the upper arm");
    for (const std::size_t i : {0, 5, 6, 7}) {
        Check(Get<std::array<float, 12>>(f.converted, i * 0x30) == Get<std::array<float, 12>>(converted, i * 0x30) &&
              Get<std::array<std::byte, 0x30>>(f.local, i * 0x30) == Get<std::array<std::byte, 0x30>>(local, i * 0x30),
              "the body and the other arm keep their animation");
    }
    Check(Get<std::array<std::byte, 0x30>>(f.local, 2 * 0x30) == Get<std::array<std::byte, 0x30>>(local, 2 * 0x30),
          "only the joint that starts a move turns in local space");
    Check(f.Read() == ArmRead::Sampled, "the posed arm is still a valid pose");
    for (const auto& point : f.sample->joints) Check(point.difference < 0.0005f, "composing the local pose gives the same arm");

    const auto posed = f.converted;
    auto other = *f.map;
    Put(f.joints, 0x1C, std::int16_t{-2});
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{solved, {}}, std::nullopt}, {}}) && f.converted == posed,
          "a broken root between the sample and the write is rejected before walking the skeleton");
    Put(f.joints, 0x1C, std::int16_t{-1});
    Put(f.skeleton, 0x34, std::int32_t{1});
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{solved, {}}, std::nullopt}, {}}) && f.converted == posed,
          "the second read checks that the joints still fit");
    Put(f.skeleton, 0x34, std::int32_t{f.kCount});
    ++other.layout;
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, other, {{ArmMove{solved, {}}, std::nullopt}, {}}) &&
          !f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {}), "a different skeleton or no arm writes nothing");
    auto broken = solved;
    broken.upper.move.x = std::numeric_limits<float>::quiet_NaN();
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{broken, {}}, std::nullopt}, {}}), "refuse a non-finite move");
    Put(f.model, 0xD0 + 0xB0 + 0x28, std::int32_t{1});
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{solved, {}}, std::nullopt}, {}}), "refuse a pose that is not complete");
    Put(f.player, 0, std::uintptr_t{1});
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{ArmMove{solved, {}}, std::nullopt}, {}}) && f.converted == posed,
          "refuse any model but the player's, and no refusal leaves a trace");
}

void ModelBoundary() {
    Fixture f;
    constexpr std::size_t page = 4096;
    auto* memory = static_cast<std::byte*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE, PAGE_NOACCESS));
    Check(memory && VirtualAlloc(memory, page, MEM_COMMIT, PAGE_READWRITE), "private model pages");
    auto* end = memory + page;
    const auto model = [&](std::byte* at, const void* owner) {
        std::memcpy(at, &f.tables.model, sizeof f.tables.model);
        std::memcpy(at + 0x48, &owner, sizeof owner);
        Put(f.player, 0xC8, at);
    };
    model(memory + 1, f.player.data());
    Check(!IsPrimaryArmModel(memory + 1, f.tables), "reject an unaligned native model before inspecting its owner");
    auto* last = end - 0x50;
    model(last, f.player.data());
    Check(IsPrimaryArmModel(last, f.tables), "the owner field can end exactly at the page boundary");
    Check(!IsPrimaryArmModel(end, f.tables) && !IsPrimaryArmModel(nullptr, f.tables), "unreadable and missing model");
    std::memcpy(last + 8, &f.tables.model, sizeof f.tables.model);
    Check(!IsPrimaryArmModel(last + 8, f.tables), "the model table is readable but its owner is not");
    model(memory, end);
    Check(!IsPrimaryArmModel(memory, f.tables), "an unreadable owner cannot be followed");
    std::memcpy(end - 8, &f.tables.player, sizeof f.tables.player);
    model(memory, end - 8);
    Check(!IsPrimaryArmModel(memory, f.tables), "the owner table alone is not a primary link");
    model(memory, f.player.data());
    Check(IsPrimaryArmModel(memory, f.tables), "the player can change models");
    Put(f.player, 0xC8, f.model.data());
    Check(!IsPrimaryArmModel(memory, f.tables), "do not cache the old primary link");
    Put(f.player, 0, f.tables.model);
    Check(!IsPrimaryArmModel(f.model.data(), f.tables), "a different owner type is refused");
    VirtualFree(memory, 0, MEM_RELEASE);
}

void SteeredModel() {
    Fixture a, b;
    Check(IsPrimaryArmModel(a.model.data(), a.tables) && IsPrimaryArmModel(b.model.data(), a.tables),
          "without a camera either primary link can be inspected");
    Check(IsPrimaryArmModel(a.model.data(), a.tables, a.player.data()) &&
          !IsPrimaryArmModel(b.model.data(), a.tables, a.player.data()),
          "the steered player's model alone can drive the hands");
    Check(IsPrimaryArmModel(b.model.data(), a.tables, b.player.data()), "follow a change of player immediately");
    Put(b.player, 0xC8, a.model.data());
    Check(!IsPrimaryArmModel(b.model.data(), a.tables, b.player.data()), "even a known owner must confirm the primary link");
    Put(b.player, 0xC8, b.model.data());
    Put(b.player, 0, a.tables.model);
    Check(!IsPrimaryArmModel(b.model.data(), a.tables, b.player.data()), "even a known owner must still be a player");
}

void Body() {
    Fixture f;
    Put(f.player, 0xE8, std::array{1000.5, -2000.25, 30.0});
    Put(f.player, 0x100, std::array<core::Vec3, 3>{core::Vec3{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}});
    const auto body = ReadBodyFrame(f.model.data(), f.tables);
    Check(body && core::Length(body->Point({999.5, -2000, 31.5}) - core::Vec3{0.25f, 1, 1.5f}) < 0.0001f &&
          core::Length(body->Direction({0, 2, 0}) - core::Vec3{2, 0, 0}) < 0.0001f, "express the world in the body's axes");
    Put(f.player, 0x100, core::Vec3{0, 2, 0});
    Check(!ReadBodyFrame(f.model.data(), f.tables), "refuse axes that are not a rotation");
    Put(f.player, 0x100, core::Vec3{0, 1, 0});
    Put(f.player, 0xC8, f.skeleton.data());
    Check(!ReadBodyFrame(f.model.data(), f.tables), "refuse a secondary model");
}

// The player's own names and parents: a root and a spine, then both arms, each with a hand of five fingers. Every joint sits one step
// further along Y than its parent, and the fingers of a hand leave it side by side along X.
struct HandsFixture : Fixture {
    struct Named { std::string name; std::int16_t parent; core::Vec3 offset; };
    static std::vector<Named> Names() {
        std::vector<Named> all{{"JNT_C_B_000_Root", -1, {}}};
        for (const char joint : {'2', '3', '4', '5'}) {
            all.push_back({std::string("JNT_C_B_00") + joint + "_Spine", static_cast<std::int16_t>(all.size() - 1), {0, 0, 1}});
        }
        for (const std::string side : {"L", "R"}) {
            const float sign = side == "L" ? -1.f : 1.f;
            all.push_back({"JNT_" + side + "_B_000_Shoulder", 4, {sign, 0, 0}});
            const auto arm = static_cast<std::int16_t>(all.size());
            all.push_back({"JNT_" + side + "_B_001_Arm", static_cast<std::int16_t>(arm - 1), {9 * sign, 0, 0}});
            all.push_back({"JNT_" + side + "_B_002_Arm", arm, {0, 1, 0}});
            all.push_back({"JNT_" + side + "_B_003_Hand", static_cast<std::int16_t>(arm + 1), {0, 1, 0}});
            const auto hand = static_cast<std::int16_t>(arm + 2);
            all.push_back({"JNT_" + side + "_H_000_HandSub", hand, {0, 0, 0}});
            for (const auto& [finger, across] : {std::pair{"050_Thumb", -2.f}, {"040_Index", -1.f}, {"030_Middle", 0.f}, {"020_Ring", 1.f}, {"010_Pinky", 2.f}}) {
                std::string name = "JNT_" + side + "_H_" + finger;
                const auto first = static_cast<std::int16_t>(all.size());
                // The ring finger leaves through a joint of its own, as on the player.
                all.push_back({name, across == 1.f ? static_cast<std::int16_t>(hand + 1) : hand, {across, 1, 0}});
                for (const char joint : {'1', '2'}) {
                    name[10] = joint;
                    all.push_back({name, static_cast<std::int16_t>(first + joint - '1'), {0, 1, 0}});
                }
            }
        }
        return all;
    }
    static constexpr std::size_t kAll = 1 + 4 + 2 * (5 + 15);
    std::vector<Named> names = Names();
    std::array<std::byte, 0x20 * kAll> all_joints{};
    std::array<std::byte, 0x30 * kAll> all_local{}, all_model{};

    HandsFixture() {
        Check(names.size() == kAll, "the fixture names every joint");
        std::array<core::Vec3, kAll> at{};
        for (std::size_t i = 0; i < kAll; ++i) {
            const auto& [name, parent, offset] = names[i];
            at[i] = parent < 0 ? offset : at[static_cast<std::size_t>(parent)] + offset;
            Put(all_joints, i * 0x20 + 0x10, name.c_str());
            Put(all_joints, i * 0x20 + 0x1C, parent);
            Put(all_local, i * 0x30, core::Quat{});
            Put(all_local, i * 0x30 + 0x10, offset);
            Put(all_local, i * 0x30 + 0x20, core::Vec3{1, 1, 1});
            Put(all_model, i * 0x30, std::array<float, 12>{1, 0, 0, at[i].x, 0, 1, 0, at[i].y, 0, 0, 1, at[i].z});
        }
        const std::size_t slot = 0xD0 + 0xB0;
        Put(model, slot + 0x30, all_local.data());
        Put(model, slot + 0x38, all_local.data() + all_local.size());
        Put(model, slot + 0x40, all_model.data());
        Put(model, slot + 0x48, all_model.data() + all_model.size());
        Put(skeleton, 0x30, static_cast<std::int32_t>(kAll));
        Put(skeleton, 0x34, static_cast<std::int32_t>(kAll));
        Put(skeleton, 0x38, all_joints.data());
    }
    std::size_t Index(std::string_view name) const {
        for (std::size_t i = 0; i < kAll; ++i) if (names[i].name == name) return i;
        Check(false, "the fixture has that joint");
        return 0;
    }
    core::Vec3 Point(std::string_view name) const {
        const auto m = Get<std::array<float, 12>>(all_model, Index(name) * 0x30);
        return {m[3], m[7], m[11]};
    }
};

void Spine() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled && f.map->spine == std::array<std::int16_t, kSpineJoints>{1, 2, 3, 4} && f.sample->spine &&
          (*f.sample->spine)[3].z == 4, "find the trunk that carries both arms");
    const auto before = f.all_model;
    constexpr float half = 0.70710678f;
    const core::Quat left{0, 0, half, half};
    const core::Vec3 up{0, 0, 0.5f};
    BodyMoves moves;
    moves.spine = std::array<core::RigidMove, kSpineJoints>{core::RigidMove{{}, {0, 0, 1}, {}}, {{}, {0, 0, 2}, {}}, {{}, {0, 0, 3}, {}}, {left, {0, 0, 4}, {}}};
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "turn the chest");
    Check(core::Length(f.Point("JNT_L_B_003_Hand") - core::Vec3{-2, -10, 4}) < 0.001f && core::Length(f.Point("JNT_C_B_005_Spine") - core::Vec3{0, 0, 4}) < 0.001f,
          "both arms go along with it");
    Check(f.Read() == ArmRead::Sampled, "the turned trunk is still a valid pose");
    for (const auto& point : f.sample->joints) Check(point.difference < 0.0005f, "composing the local pose gives the same trunk");
    Check(Get<std::array<float, 12>>(f.all_model, 0) == Get<std::array<float, 12>>(before, 0), "the hips keep their animation");

    Put(f.all_joints, f.Index("JNT_R_B_001_Arm") * 0x20 + 0x1C, std::int16_t{2});
    Check(f.Read() == ArmRead::Sampled && f.map->spine[0] == -1 && !f.sample->spine, "a trunk that does not carry both arms is left alone");
}

void Sleeves() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled, "find a spine and two arms");
    constexpr float half = 0.70710678f;
    BodyMoves moves{};
    moves.spine.emplace().back() = {{0, 0, half, half}, {0, 0, 4}, {}};
    moves.clavicles = core::RigidMove{};
    ArmMove left{};
    left.ik.upper = left.ik.forearm = left.ik.hand = {{}, {}, {0, 0, 0.05f}};
    moves.arms[0] = left;
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "tip the chest without dragging the sleeves over the hands");
    Check(core::Length(f.Point("JNT_L_B_000_Shoulder") - core::Vec3{-1, 0, 4}) < 0.001f, "the sleeve stays with the shoulder");
    Check(core::Length(f.Point("JNT_L_B_003_Hand") - core::Vec3{-10, 2, 4.05f}) < 0.001f, "the tracked wrist still moves");
    Check(core::Length(f.Point("JNT_R_B_003_Hand") - core::Vec3{10, 2, 4}) < 0.001f, "the other sleeve still carries its own arm");
    Check(f.Read() == ArmRead::Sampled, "read the separated shoulders");
    for (const auto& p : f.sample->joints) Check(p.difference < 0.0005f, "both sleeves and both wrists compose again");

    HandsFixture changed;
    Check(changed.Read() == ArmRead::Sampled && changed.map->clavicles[0] >= 0, "the original shoulders were cached");
    Put(changed.all_joints, changed.Index("JNT_R_B_001_Arm") * 0x20 + 0x1C, std::int16_t{4});
    Check(changed.Read() == ArmRead::Sampled && changed.map->clavicles[0] < 0 && changed.sample->spine,
          "a missing shoulder link invalidates the pair, without invalidating the trunk");
    Check(changed.poses.PosePlayerBody(changed.model.data(), changed.tables, *changed.map, moves), "a different rig can still reach");
    Check(core::Length(changed.Point("JNT_L_B_000_Shoulder") - core::Vec3{-1, 0, 4}) < 0.001f,
          "a different shoulder chain keeps the chest untilted");
}

// When the chest steps back to clear the headset, the controller still carries the arm.
void DifferentShoulderOrigin() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled, "the wrist and its accessories start on the same arm");
    const auto before = f.all_local;
    constexpr float half = 0.70710678f;
    const core::RigidMove chest{{0, 0, half, half}, {0, 0, 4}, {}};
    auto shoulder = chest;
    shoulder.move = {0.08f, -0.05f, 0.01f};
    BodyMoves moves{};
    moves.spine.emplace().back() = chest;
    ArmMove left{};
    left.ik.upper = left.ik.forearm = left.ik.hand = shoulder;
    moves.arms[0] = left;
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "a tracked arm can have its own shoulder origin");
    Check(f.Read() == ArmRead::Sampled, "read the arm after writing the pose");
    for (const auto& point : f.sample->joints) Check(point.difference < 0.0005f, "the attached arm must compose to the same wrist");
    for (const auto& point : f.sample->hands[0]->tips) Check(point.difference < 0.0005f, "fingers and their attachments agree");
    Check(core::Length(f.Point("JNT_L_B_003_Hand") - (core::Vec3{-2, -10, 4} + shoulder.move)) < 0.001f,
          "the hand stays at the tracked position");
    for (std::size_t i = 0; i < f.names.size(); ++i) {
        if (i != f.Index("JNT_L_B_001_Arm"))
            Check(!std::memcmp(f.all_local.data() + i * 0x30 + 0x10, before.data() + i * 0x30 + 0x10, 12),
                  "a single shoulder correction leaves all other bone offsets intact");
        Check(!std::memcmp(f.all_local.data() + i * 0x30 + 0x1C, before.data() + i * 0x30 + 0x1C, 20),
              "no scale or padding is touched");
    }
}

// A hand out of the arm's reach. The game draws an elbow and a wrist where their bones end, whatever their local place says: run
// S043 wrote both farther out and the glove stayed behind. Only the shoulder may leave its place.
void ArmLeavesItsShoulder() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled, "read the arms");
    const auto before = f.all_model;
    const auto before_local = f.all_local;
    const auto joint = [&](std::size_t i) { return f.sample->joints[i].model; };
    const core::Vec3 target{-10.9f, 1.8f, 5.6f};
    core::ArmIkInput input{joint(0), joint(1), joint(2), target, {-10, 0, -1}, true, {0, .6f, 0, .8f}, {}};
    input.farthest = 1.9f;
    const auto solved = core::SolveArmIk(input);
    Check(solved.status == core::ArmIkStatus::Ok, "the arm goes to the hand");
    BodyMoves moves{};
    moves.spine.emplace();
    moves.arms[0] = ArmMove{solved, FingersAt({1, 0, 0})};
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "write it");
    const auto at = [&](std::string_view name) { return Get<std::array<float, 12>>(f.all_model, f.Index(name) * 0x30); };
    const auto skin = [&](std::string_view name, core::Vec3 p) {
        const auto m = at(name);
        return core::Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
                          m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
    };
    const auto meets = [](core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < .001f; };
    Check(meets(f.Point("JNT_L_B_002_Arm"), solved.solved_elbow) && meets(f.Point("JNT_L_B_003_Hand"), target), "both joints stand where they were solved");
    Check(meets(skin("JNT_L_B_001_Arm", {0, 1, 0}), solved.solved_elbow) && meets(skin("JNT_L_B_002_Arm", {0, 1, 0}), target),
          "the skin of each bone ends at the next joint");
    for (const auto name : {"JNT_L_B_002_Arm", "JNT_L_B_003_Hand"}) {
        const auto offset = f.Index(name) * 0x30 + 0x10;
        Check(core::Length(Get<core::Vec3>(f.all_local, offset) - Get<core::Vec3>(before_local, offset)) < .0001f,
              "neither the elbow nor the wrist leaves the end of its bone, which the picture would not show");
    }
    for (const auto name : {"JNT_L_B_001_Arm", "JNT_L_B_002_Arm", "JNT_L_B_003_Hand", "JNT_L_H_040_Index", "JNT_L_H_042_Index", "JNT_L_H_000_HandSub"}) {
        const auto m = at(name);
        for (std::size_t axis = 0; axis < 3; ++axis)
            Check(std::abs(core::Length({m[axis], m[axis + 4], m[axis + 8]}) - 1) < .001f, "arm and glove keep their own size");
    }
    Check(std::abs(core::Length(f.Point("JNT_L_H_040_Index") - target) - std::sqrt(2.f)) < .001f, "down to where its fingers leave it");
    for (std::size_t i = 0; i < f.names.size(); ++i) {
        if (f.names[i].name.starts_with("JNT_R"))
            Check(Get<std::array<float, 12>>(f.all_model, i * 0x30) == Get<std::array<float, 12>>(before, i * 0x30), "the other arm stays");
    }
    Check(f.Read() == ArmRead::Sampled, "read the arm that left");
    for (const auto& point : f.sample->joints) Check(point.difference < .001f, "what hangs on the wrist finds it at the same place");
    for (const auto& point : f.sample->hands[0]->tips) Check(point.difference < .001f, "and so does what hangs on a finger");
}

void ClavicleTurnsWithTheSleeve() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled && f.sample->sockets[0] && f.sample->sockets[1],
          "both named sockets are sampled with their own shoulders");
    const auto pivot = *f.sample->sockets[0];
    Check(core::Length(pivot - core::Vec3{-1, 0, 4}) < .0001f, "the left socket is at its native joint");
    const auto before = f.all_local;
    BodyMoves moves{};
    moves.spine.emplace();
    ArmMove left{};
    left.shoulder_glide = {0, .02f, -.02f};
    left.socket_turn = core::Quat{0, 0, std::sin(-.15f), std::cos(-.15f)};
    left.ik.upper = left.ik.forearm = left.ik.hand = {*left.socket_turn, pivot, left.shoulder_glide};
    moves.arms[0] = left;
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "apply one socket turn and glide together");
    const auto at = f.Index("JNT_L_B_001_Arm") * 0x30 + 0x10;
    Check(!std::memcmp(f.all_local.data() + at, before.data() + at, 12), "the arm does not stretch from a turning socket");
    Check(core::Length(f.Point("JNT_L_B_000_Shoulder") - pivot - left.shoulder_glide) < .0001f, "the sleeve pivots at its root");
    Check(core::Length(f.Point("JNT_R_B_003_Hand") - core::Vec3{10, 2, 4}) < .0001f, "only the reaching side turns");
    Check(f.Read() == ArmRead::Sampled, "read the turned shoulder");
    for (const auto& point : f.sample->joints) Check(point.difference < .0005f, "the rotated sleeve composes to the arm again");
    const auto model = f.all_model;
    moves.arms[0]->socket_turn = core::Quat{0, 0, .6f, .8f};
    Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves) && model == f.all_model,
          "a turn beyond the clavicle limit cannot write a partial pose");
}

void SleeveFollowsShoulderGlide() {
    for (const bool collar_tipped : {false, true}) {
        HandsFixture f;
        Check(f.Read() == ArmRead::Sampled && f.map->clavicles[0] >= 0, "find both sleeve joints");
        BodyMoves moves{};
        moves.spine.emplace();
        if (collar_tipped) moves.clavicles = core::RigidMove{};
        ArmMove left{};
        left.shoulder_glide = {0.03f, 0, 0.04f};
        left.ik.upper = left.ik.forearm = left.ik.hand = {{}, {}, left.shoulder_glide};
        moves.arms[0] = left;
        Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "move a tracked arm at the edge of reach");
        Check(core::Length(f.Point("JNT_L_B_000_Shoulder") - (core::Vec3{-1, 0, 4} + left.shoulder_glide)) < 0.001f,
              "the left sleeve follows the extra travel of its tracked shoulder");
        Check(core::Length(f.Point("JNT_R_B_000_Shoulder") - core::Vec3{1, 0, 4}) < 0.001f,
              "the left arm never pulls the right sleeve");
        Check(core::Length(f.Point("JNT_L_B_003_Hand") - (core::Vec3{-10, 2, 4} + left.shoulder_glide)) < 0.001f,
              "matching the sleeve does not change the solved wrist");
        Check(f.Read() == ArmRead::Sampled, "read the attached sleeves after posing");
        const auto before = f.converted;
        for (const float dx : {.66f, std::numeric_limits<float>::quiet_NaN()}) {
            moves.arms[0]->shoulder_glide = {dx, 0, 0};
            Check(!f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves) && f.converted == before,
                  "a sleeve offset outside the reach solver's range cannot touch the pose");
        }
        for (const auto& p : f.sample->joints) Check(p.difference < 0.0005f, "the sleeve and arm recompose to model space");
    }
}

void Trigger() {
    const auto pulled = [](float amount) {
        HandsFixture f;
        Check(f.Read() == ArmRead::Sampled && f.sample->hands[1], "the right hand is present");
        ArmMove hand{{}, FingersAt({1, 1, 1}), 0, amount};
        Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{std::nullopt, hand}, {}}), "the trigger hand is posed");
        Check(f.Read() == ArmRead::Sampled && f.sample->hands[1]->tips[kIndexFinger].difference < .0005f,
              "the index finger and its attachments agree");
        for (std::size_t finger = 0; finger < kFingers; ++finger) {
            for (std::size_t joint = 0; joint < 3; ++joint) {
                if (finger == kIndexFinger && joint) continue;
                const auto at = static_cast<std::size_t>(f.map->fingers[1][finger][joint]) * 0x30;
                Check(Get<core::Quat>(f.all_local, at).w == 1, "the native grip and index knuckle stay in place");
            }
        }
        return Get<core::Quat>(f.all_local, f.Index("JNT_R_H_041_Index") * 0x30).x;
    };
    const float rest = pulled(0), half = pulled(.5f), full = pulled(1);
    Check(rest == 0 && half > rest && full > half && full < .17f, "only a small, progressive trigger pull bends the index");
}

void Fingers() {
    HandsFixture f;
    Check(f.Read() == ArmRead::Sampled && f.sample->hands[0] && f.sample->hands[1], "both hands have all their fingers");
    for (std::size_t side = 0; side < 2; ++side) {
        const std::string hand = side == 0 ? "JNT_L_H_0" : "JNT_R_H_0";
        const std::array<std::string, kFingers> fingers{"5@_Thumb", "4@_Index", "3@_Middle", "2@_Ring", "1@_Pinky"};
        for (std::size_t finger = 0; finger < kFingers; ++finger) {
            for (std::size_t joint = 0; joint < 3; ++joint) {
                auto name = hand + fingers[finger];
                name.replace(name.find('@'), 1, 1, static_cast<char>('0' + joint));
                Check(static_cast<std::size_t>(f.map->fingers[side][finger][joint]) == f.Index(name), "each joint has its place");
            }
        }
    }
    const auto& left = *f.sample->hands[0];
    Check(left.index.x == -11 && left.middle.x == -10 && left.little.x == -8 && left.tips[kRingFinger].model.y == 5 &&
          left.tips[kRingFinger].difference == 0, "read the knuckles and the tips from the pose");

    const auto joint = [&](std::size_t i) { return f.sample->joints[i].model; };
    const core::Vec3 target{-9.5f, 1.2f, 4.8f};
    const ArmMove arm{core::SolveArmIk({joint(0), joint(1), joint(2), target, {-10, 0, -1}, false, {}, {}}), FingersAt({1, 0, 0})};
    const auto right = f.all_model;
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, {{arm, std::nullopt}, {}}), "pose the left arm and close its index finger");
    const auto turns = FingersAt({1, 0, 0});
    for (std::size_t finger = 0; finger < kFingers; ++finger) {
        for (std::size_t i = 0; i < 3; ++i) {
            const auto at = static_cast<std::size_t>(f.map->fingers[0][finger][i]) * 0x30;
            const auto q = Get<core::Quat>(f.all_local, at), wanted = turns[finger][i];
            Check(std::abs(std::abs(q.x * wanted.x + q.y * wanted.y + q.z * wanted.z + q.w * wanted.w) - 1) < 0.0001f, "each joint gets its orientation");
        }
    }
    Check(core::Length(f.Point("JNT_L_B_003_Hand") - target) < 0.0005f, "the wrist is where the arm puts it");
    for (std::size_t i = f.Index("JNT_R_B_001_Arm") * 0x30; i < right.size(); ++i) Check(f.all_model[i] == right[i], "the other hand keeps its animation");
    Check(f.Read() == ArmRead::Sampled && f.sample->hands[0], "the posed hand is still a valid pose");
    for (const auto& tip : f.sample->hands[0]->tips) Check(tip.difference < 0.0005f, "composing the local pose gives the same fingers");
    const float straight = core::Length(core::Vec3{-1, 3, 0});
    Check(core::Length(f.sample->hands[0]->tips[kIndexFinger].model - joint(2)) < 0.75f * straight, "the closed finger comes back to the palm");

    HandsFixture kept;
    Check(kept.Read() == ArmRead::Sampled, "a fresh hand");
    const auto unposed = kept.all_local;
    auto only_arm = arm;
    only_arm.fingers.reset();
    Check(f.poses.PosePlayerBody(kept.model.data(), kept.tables, *kept.map, {{only_arm, std::nullopt}, {}}),
          "reuse the storage of a closed hand for a new model that poses only the arm");
    const auto finger = kept.Index("JNT_L_H_041_Index") * 0x30;
    Check(Get<std::array<std::byte, 0x30>>(kept.all_local, finger) == Get<std::array<std::byte, 0x30>>(unposed, finger),
          "the new frame inherits no finger targets from the previous one");
    auto holding = arm;
    holding.own = 0.5f;
    Check(kept.poses.PosePlayerBody(kept.model.data(), kept.tables, *kept.map, {{holding, std::nullopt}, {}}), "a hand that is taking hold of something");
    const auto half = Get<core::Quat>(kept.all_local, finger), closed = turns[kIndexFinger][1];
    Check(half.x > 0.4f * closed.x && half.x < 0.6f * closed.x, "has its fingers halfway between both");

    HandsFixture lost;
    Put(lost.all_joints, lost.Index("JNT_R_H_032_Middle") * 0x20 + 0x1C, static_cast<std::int16_t>(lost.Index("JNT_L_H_031_Middle")));
    Check(lost.Read() == ArmRead::Sampled && lost.sample->hands[0] && !lost.sample->hands[1], "a joint of the other hand is no finger of this one");

    Fixture plain;
    Check(plain.Read() == ArmRead::Sampled && !plain.sample->hands[0] && !plain.sample->hands[1],
          "a skeleton without named fingers still gives its arms");
}
}  // namespace

// What hangs from the head, and from the neck up to the chest.
void Head() {
    Fixture f;
    const auto read = [&] { return ReadHeadJoints(reinterpret_cast<std::uintptr_t>(f.skeleton.data()), f.tables.skeleton); };
    Check(!read(), "a skeleton that names no head has none");
    const auto name = [&](std::size_t joint, const char* text) { Put(f.joints, joint * 0x20 + 0x10, text); };
    name(0, "JNT_C_B_005_Spine"), name(5, "JNT_C_B_007_Neck"), name(6, "JNT_C_B_008_Head"), name(7, "hair_01");
    auto head = read();
    Check(head && head->head == 6 && head->all.count() == 2 && head->all[6] && head->all[7], "the hair hangs from the head");
    Check(head->neck.count() == 3 && head->neck[5] && !head->neck[0] && !head->neck[1], "the neck ends at the chest");
    name(0, "Root");
    head = read();
    Check(head && head->neck.count() == static_cast<std::size_t>(Fixture::kCount), "a face or a hat whose skeleton has no chest is all of the head");
    Check(!ReadHeadJoints(reinterpret_cast<std::uintptr_t>(f.skeleton.data()), f.tables.skeleton + 8), "another kind of thing has none");
}

int main() {
    ModelBoundary();
    Head();
    SteeredModel();
    Spine();
    Sleeves();
    DifferentShoulderOrigin();
    SleeveFollowsShoulderGlide();
    ArmLeavesItsShoulder();
    ClavicleTurnsWithTheSleeve();
    Trigger();
    Fingers();
    PosesOneArm();
    Body();
    Fixture numbered;
    const char* names[]{"Jnt_C_B_000_Root", "Jnt_L_B_001_Arm", "Jnt_L_B_000_Shoulder",
                        "Jnt_L_B_002_Arm", "Jnt_L_B_003_Hand", "Jnt_R_B_001_Arm",
                        "Jnt_R_B_002_Arm", "Jnt_R_B_003_Hand"};
    for (std::size_t i = 0; i < std::size(names); ++i) Put(numbered.joints, i * 0x20 + 0x10, names[i]);
    Check(numbered.Read() == ArmRead::Sampled && numbered.map &&
          numbered.map->indices == std::array<std::int16_t, 6>{1, 3, 4, 5, 6, 7},
          "the numbered player arm joints locate shoulders at the upper arms, excluding the clavicle");
    Fixture f;
    const auto before_model = f.model;
    const auto before_pose = f.local;
    const auto before_converted = f.converted;
    Check(f.Read() == ArmRead::Sampled && f.sample && f.map, "find named arms in the active player pose");
    Check(f.map->indices == std::array<std::int16_t, 6>{1, 3, 4, 5, 6, 7}, "walk ancestors and disregard twist joints");
    for (const auto& point : f.sample->joints) Check(point.difference < 0.0001f, "local FK agrees with model matrices");
    Check(f.model == before_model && f.local == before_pose && f.converted == before_converted, "native memory is read only");

    Put(f.converted, 4 * 0x30 + 0xC, 9.f);
    Check(f.Read() == ArmRead::Sampled && std::abs(f.sample->joints[2].difference - 1) < 0.001f,
          "report both paths when they disagree");
    Put(f.player, 0, std::uintptr_t{1});
    Check(f.Read() == ArmRead::OtherModel && !f.sample, "reject a nonplayer even when its layout is identical");
    Put(f.player, 0, f.tables.player);
    Put(f.player, 0xC8, f.skeleton.data());
    Check(f.Read() == ArmRead::OtherModel && !f.sample, "reject secondary models of the player");
    Put(f.player, 0xC8, f.model.data());

    Put(f.model, 0x230, std::int32_t{2});
    Check(f.Read() == ArmRead::Unavailable && !f.sample, "bound the active pose index");
    Put(f.model, 0x230, std::int32_t{1});
    const std::size_t slot = 0xD0 + 0xB0;
    Put(f.model, slot + 0x48, f.converted.data() + f.converted.size() - 1);
    Check(f.Read() == ArmRead::Unavailable && !f.sample, "refuse a truncated converted pose");
    Put(f.model, slot + 0x48, f.converted.data() + f.converted.size());
    Put(f.model, slot + 0x30, std::uintptr_t{1});
    Check(f.Read() == ArmRead::Unavailable && !f.sample, "refuse an unreadable pose range");
    Put(f.model, slot + 0x30, f.local.data());
    Put(f.local, 0x10, std::numeric_limits<float>::infinity());
    Check(f.Read() == ArmRead::Unavailable && !f.sample, "reject nonfinite joint transforms");
    Put(f.local, 0x10, 10.f);
    Put(f.joints, 2 * 0x20 + 0x1C, std::int16_t{2});
    Check(f.Read() == ArmRead::Unavailable && !f.sample, "reject a cyclic parent chain");
    Put(f.joints, 2 * 0x20 + 0x1C, std::int16_t{1});

    const char* unknown = "RightToolMount";
    Put(f.joints, 7 * 0x20 + 0x10, unknown);
    Put(f.skeleton, 0x80, std::uint32_t{54321});
    Check(f.Read() == ArmRead::NoArmChain && !f.sample && !f.map, "the old joint map cannot survive a new layout");
}
