// The hips, the legs and a longer waist written into a whole skeleton, with the names and parents of the player's own.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "decima/arm_pose.h"

namespace {
using namespace decima;
using core::Vec3;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "body pose: %s\n", why);
    std::exit(1);
}

struct Named {
    std::string name;
    std::int16_t parent;
    Vec3 offset;  // from the parent, in its own axes
};

struct Body {
    std::vector<Named> names{{"JNT_C_B_000_Root", -1, {}}, {"JNT_C_B_001_Hips", 0, {0, 0, 1}}, {"JNT_C_B_002_Spine", 1, {0, 0, .03f}},
                             {"JNT_C_B_003_Spine", 2, {0, 0, .07f}}, {"JNT_C_B_004_Spine", 3, {0, 0, .07f}}, {"JNT_C_B_005_Spine", 4, {0, 0, .07f}}};
    ArmPoses poses;
    ArmPoseTables tables{0x100, 0x200, 0x300};
    std::vector<std::byte> model = std::vector<std::byte>(0x240), player = std::vector<std::byte>(0x130), skeleton = std::vector<std::byte>(0x88);
    std::vector<std::byte> joints, local, posed;
    std::optional<ArmJointMap> map;
    std::optional<ArmPoseSample> sample;

    static void Put(std::vector<std::byte>& data, std::size_t offset, const auto& value) {
        Check(offset + sizeof value <= data.size(), "the fixture owns the field");
        std::memcpy(data.data() + offset, &value, sizeof value);
    }
    explicit Body(bool legs = true) {
        for (const std::string side : {"R", "L"}) {
            const float out = side == "L" ? -1.f : 1.f;
            const auto at = static_cast<std::int16_t>(names.size());
            names.push_back({"JNT_" + side + "_B_000_Shoulder", 5, {.02f * out, 0, .15f}});
            names.push_back({"JNT_" + side + "_B_001_Arm", at, {.17f * out, 0, 0}});
            names.push_back({"JNT_" + side + "_B_002_Arm", static_cast<std::int16_t>(at + 1), {0, 0, -.28f}});
            names.push_back({"JNT_" + side + "_B_003_Hand", static_cast<std::int16_t>(at + 2), {0, .1f, -.22f}});
        }
        for (const std::string side : {"R", "L"}) {
            if (!legs && side == "L") break;
            const auto at = static_cast<std::int16_t>(names.size());
            names.push_back({"JNT_" + side + "_B_100_Leg", 1, {side == "L" ? -.09f : .09f, 0, -.04f}});
            names.push_back({"JNT_" + side + "_B_101_Leg", at, {0, .02f, -.43f}});
            names.push_back({"JNT_" + side + "_B_102_Foot", static_cast<std::int16_t>(at + 1), {0, -.04f, -.42f}});
            names.push_back({"JNT_" + side + "_B_103_Toe", static_cast<std::int16_t>(at + 2), {0, .13f, -.07f}});
        }
        const std::size_t count = names.size(), slot = 0xD0 + 0xB0;
        joints.resize(count * 0x20);
        local.resize(count * 0x30);
        posed.resize(count * 0x30);
        // The hips are turned, as they are in every step, so a wrong basis shows.
        const core::Quat hips{0, 0, std::sin(.2f), std::cos(.2f)};
        std::vector<core::Quat> turn(count);
        std::vector<Vec3> at(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& [name, parent, offset] = names[i];
            const auto own = i == 1 ? hips : core::Quat{};
            const auto p = static_cast<std::size_t>(parent < 0 ? 0 : parent);
            turn[i] = parent < 0 ? own : core::Multiply(turn[p], own);
            at[i] = parent < 0 ? offset : at[p] + core::Rotate(turn[p], offset);
            Put(joints, i * 0x20 + 0x10, name.c_str());
            Put(joints, i * 0x20 + 0x1C, parent);
            Put(local, i * 0x30, own);
            Put(local, i * 0x30 + 0x10, offset);
            Put(local, i * 0x30 + 0x20, Vec3{1, 1, 1});
            const auto x = core::Rotate(turn[i], {1, 0, 0}), y = core::Rotate(turn[i], {0, 1, 0}), z = core::Rotate(turn[i], {0, 0, 1});
            Put(posed, i * 0x30, std::array<float, 12>{x.x, y.x, z.x, at[i].x, x.y, y.y, z.y, at[i].y, x.z, y.z, z.z, at[i].z});
        }
        Put(model, 0, tables.model);
        Put(model, 0x48, player.data());
        Put(model, 0x230, std::int32_t{1});
        Put(model, slot + 0x20, skeleton.data());
        Put(model, slot + 0x28, std::int32_t{3});
        Put(model, slot + 0x30, local.data());
        Put(model, slot + 0x38, local.data() + local.size());
        Put(model, slot + 0x40, posed.data());
        Put(model, slot + 0x48, posed.data() + posed.size());
        Put(player, 0, tables.player);
        Put(player, 0xC8, model.data());
        Put(skeleton, 0, tables.skeleton);
        Put(skeleton, 0x30, static_cast<std::int32_t>(count));
        Put(skeleton, 0x34, static_cast<std::int32_t>(count));
        Put(skeleton, 0x38, joints.data());
        Put(skeleton, 0x80, std::uint32_t{77});
        Check(poses.ReadPlayerArms(model.data(), tables, map, sample) == ArmRead::Sampled, "sample the body");
    }
    std::size_t Index(std::string_view name) const {
        for (std::size_t i = 0; i < names.size(); ++i) if (names[i].name == name) return i;
        Check(false, "the fixture has that joint");
        return 0;
    }
    Vec3 Point(std::string_view name) const {  // as the picture has it
        std::array<float, 12> m;
        std::memcpy(&m, posed.data() + Index(name) * 0x30, sizeof m);
        return {m[3], m[7], m[11]};
    }
    Vec3 Composed(std::string_view name) const {  // as an attachment works it out from the local pose
        Vec3 point{};
        for (auto i = static_cast<int>(Index(name)); i >= 0; i = names[static_cast<std::size_t>(i)].parent) {
            core::Quat q;
            Vec3 t;
            std::memcpy(&q, local.data() + static_cast<std::size_t>(i) * 0x30, sizeof q);
            std::memcpy(&t, local.data() + static_cast<std::size_t>(i) * 0x30 + 0x10, sizeof t);
            point = t + core::Rotate(q, point);
        }
        return point;
    }
};

bool Near(Vec3 a, Vec3 b) { return core::Length(a - b) < .0005f; }

BodyMoves Taller(const Body& f, Vec3 hips, Vec3 step) {
    BodyMoves moves;
    std::array<core::RigidMove, kSpineJoints> spine;
    for (std::size_t i = 0; i < spine.size(); ++i) spine[i] = {{}, (*f.sample->spine)[i], hips + step * static_cast<float>(i + 1)};
    moves.spine = spine;
    LowerMoves lower{{{}, f.sample->legs->hips, hips}, {}};
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& [thigh, shin, foot] = f.sample->legs->joints[side];
        const auto knee = shin + hips * .5f;
        lower.legs[side] = {core::RigidMove{core::RotationBetween(shin - thigh, knee - thigh - hips), thigh, hips},
                            core::RigidMove{core::RotationBetween(foot - shin, foot - knee), shin, knee - shin}, core::RigidMove{{}, foot, {}}};
    }
    moves.lower = lower;
    return moves;
}

void ATallerBodyKeepsItsFeet() {
    Body f;
    Check(f.map->hips == 1 && f.map->legs[0][0] == static_cast<std::int16_t>(f.Index("JNT_L_B_100_Leg")) &&
              f.map->legs[1][2] == static_cast<std::int16_t>(f.Index("JNT_R_B_102_Foot")) && f.sample->legs, "find the hips and both legs by name");
    Check(Near(f.sample->legs->joints[0][1], f.Point("JNT_L_B_101_Leg")), "and where they are");
    Check(f.sample->legs->toes[0] && Near(*f.sample->legs->toes[0], f.Point("JNT_L_B_103_Toe")) && f.sample->legs->toes[1] &&
              Near(*f.sample->legs->toes[1], f.Point("JNT_R_B_103_Toe")), "with the toes of each");
    const Body before;
    const Vec3 hips{0, -.1f, .12f}, step{0, 0, .02f};
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, Taller(f, hips, step)), "write a taller body");
    Check(Near(f.Point("JNT_C_B_001_Hips"), before.Point("JNT_C_B_001_Hips") + hips), "the hips go up and back");
    Check(Near(f.Point("JNT_C_B_005_Spine"), before.Point("JNT_C_B_005_Spine") + hips + step * 4), "the waist gets longer");
    for (const char* name : {"JNT_L_B_003_Hand", "JNT_R_B_001_Arm"})
        Check(Near(f.Point(name), before.Point(name) + hips + step * 4), "and the arms go along with the chest");
    for (const char* name : {"JNT_L_B_102_Foot", "JNT_R_B_102_Foot", "JNT_L_B_103_Toe", "JNT_R_B_103_Toe"})
        Check(Near(f.Point(name), before.Point(name)), "the feet stay on the ground");
    Check(Near(f.Point("JNT_L_B_101_Leg"), before.Point("JNT_L_B_101_Leg") + hips * .5f), "with the knee in between");
    for (const auto& joint : f.names)
        Check(Near(f.Composed(joint.name), f.Point(joint.name)), "what hangs on the body works out the same places from the local pose");
}

void WithoutLegsTheRestIsUntouched() {
    Body f;
    const auto local = f.local, posed = f.posed;
    auto moves = Taller(f, {}, {});
    moves.lower.reset();
    Check(f.poses.PosePlayerBody(f.model.data(), f.tables, *f.map, moves), "a trunk alone");
    for (const char* name : {"JNT_C_B_001_Hips", "JNT_L_B_100_Leg", "JNT_L_B_102_Foot", "JNT_R_B_101_Leg"}) {
        const auto at = f.Index(name) * 0x30;
        Check(!std::memcmp(local.data() + at, f.local.data() + at, 0x30) && !std::memcmp(posed.data() + at, f.posed.data() + at, 0x30),
              "leaves the hips and the legs to the animation");
    }
    const Body one(false);
    Check(one.map->hips < 0 && !one.sample->legs && one.sample->spine, "a skeleton with one leg has no legs here, and keeps its trunk");
}

}  // namespace

int main() {
    ATallerBodyKeepsItsFeet();
    WithoutLegsTheRestIsUntouched();
}
