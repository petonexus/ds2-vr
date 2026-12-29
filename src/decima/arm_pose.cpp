#include "decima/arm_pose.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string_view>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kPlayerPrimaryModel = 0xC8;
constexpr std::size_t kModelOwner = 0x48, kActive = 0x230;
constexpr std::size_t kEntityTransform = 0xE8;  // Entity.Orientation: three doubles, then three axes
constexpr std::size_t kPoseStart = 0xD0, kPoseStride = 0xB0;
constexpr std::size_t kNameBytes = 64;

// Only the fields read from the two native pose slots, starting at slot +0x20.
struct PoseFields {
    Address skeleton;
    std::int32_t state;
    std::uint32_t flags;
    Address local, local_end, model, model_end;
    bool operator==(const PoseFields&) const = default;
};

struct SkeletonFields {
    Address table;
    std::byte prefix[0x30 - sizeof(Address)];
    std::int32_t count, capacity;
    Address joints;
    std::byte before_hash[0x80 - 0x40];
    std::uint32_t layout;
};

struct Joint {
    JointId id;
    Address name;
    float distance;
    std::int16_t parent;
    std::uint16_t reserved;
};

struct LocalTransform {
    core::Quat orientation;
    core::Vec3 translation;
    float translation_padding;
    core::Vec3 scale;
    float scale_padding;
};

using ModelTransform = std::array<float, 12>;

static_assert(offsetof(PoseFields, local) == 0x10 && offsetof(PoseFields, model) == 0x20);
static_assert(offsetof(SkeletonFields, joints) == 0x38 && offsetof(SkeletonFields, layout) == 0x80);
static_assert(sizeof(Joint) == 0x20 && offsetof(Joint, name) == 0x10 && offsetof(Joint, parent) == 0x1C);
static_assert(sizeof(LocalTransform) == 0x30 && offsetof(LocalTransform, translation) == 0x10 &&
              offsetof(LocalTransform, scale) == 0x20 && sizeof(ModelTransform) == 0x30);

bool Write(Address address, const void* data, std::size_t size) noexcept {
    __try {
        std::memcpy(reinterpret_cast<void*>(address), data, size);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Only the synchronous SkinnedModelEvaluate callback supplies a live model argument.
// Read its two fields with a narrow fault boundary. No owner pointer is followed here.
bool ModelArgument(Address model, Address expected, Address& owner) noexcept {
    if (!model || model % alignof(Address) || model > UINTPTR_MAX - kModelOwner - sizeof(Address)) return false;
    __try {
        Address table;
        std::memcpy(&table, reinterpret_cast<const void*>(model), sizeof table);
        if (table != expected) return false;
        std::memcpy(&owner, reinterpret_cast<const void*>(model + kModelOwner), sizeof owner);
        return owner && !(owner % alignof(Address));
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

Address OwnerOf(Address model, const ArmPoseTables& tables, bool argument = false, const void* player = nullptr) noexcept {
    if (!tables.model || !tables.player) return 0;
    Address owner = 0;
    if (argument) {
        if (!ModelArgument(model, tables.model, owner)) return 0;
        // Reject unrelated models before touching their owner. A match still needs both checked reads below.
        if (player && owner != reinterpret_cast<Address>(player)) return 0;
    } else {
        // All later checks, including those before posing the player, reread the header through the system.
        struct Header {
            Address table;
            std::byte other[kModelOwner - sizeof(Address)];
            Address owner;
        } header;
        static_assert(offsetof(Header, owner) == kModelOwner);
        if (!ReadMemory(model, header) || header.table != tables.model) return 0;
        owner = header.owner;
    }
    Address owner_table = 0, main_model = 0;
    if (!ReadMemory(owner, owner_table) || owner_table != tables.player || owner > UINTPTR_MAX - kPlayerPrimaryModel ||
        !ReadMemory(owner + kPlayerPrimaryModel, main_model) || main_model != model) return 0;
    return owner;
}

bool Extent(Address start, Address end, std::size_t count, std::size_t stride) noexcept {
    return start && end > start && end - start == count * stride;
}

std::size_t JointName(Address name, std::array<char, kNameBytes>& normalized) noexcept {
    if (!name) return 0;
    // ReadMemory already checks the whole range. Only a name crossing a page boundary
    // can end just before another region. Avoid querying the extent of a large game
    // allocation for every joint of every mesh as a jump hides the body.
    static const auto page = [] {
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        return system.dwPageSize;
    }();
    auto size = kNameBytes;
    if (page - name % page < size) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(name), &region, sizeof region)) return 0;
        size = std::min(size, region.RegionSize - (name - reinterpret_cast<Address>(region.BaseAddress)));
    }
    std::array<char, kNameBytes> text{};
    if (!ReadMemory(name, text.data(), size)) return 0;
    std::size_t kept = 0;
    for (const char c : std::span(text).first(size)) {
        if (!c) return kept;
        if (c >= 'A' && c <= 'Z') normalized[kept++] = static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) normalized[kept++] = c;
        else if (c != '_' && c != '.' && c != '-' && c != ' ' && c != ':') return 0;
    }
    return 0;
}

int ArmRole(std::string_view name) noexcept {
    // The numbered chain starts one joint below the clavicle. Require the exact body channel.
    if (name.starts_with("jntlb") || name.starts_with("jntrb")) {
        const int first = name[3] == 'l' ? 0 : 3;
        const auto part = name.substr(5);
        if (part == "001arm") return first;
        if (part == "002arm") return first + 1;
        if (part == "003hand") return first + 2;
        return -1;
    }
    constexpr std::array prefixes{std::string_view{"left"}, std::string_view{"l"},
                                   std::string_view{"right"}, std::string_view{"r"}};
    for (std::size_t i = 0; i < prefixes.size(); ++i) {
        const auto side = prefixes[i];
        for (bool prefix : {true, false}) {
            if (!(prefix ? name.starts_with(side) : name.ends_with(side))) continue;
            const auto part = prefix ? name.substr(side.size()) : name.substr(0, name.size() - side.size());
            const int first = static_cast<int>(i / 2) * 3;
            if (part == "upperarm" || part == "armupper" || part == "arm" || part == "shoulder") return first;
            if (part == "forearm" || part == "lowerarm" || part == "armlower" || part == "elbow") return first + 1;
            if (part == "hand" || part == "wrist") return first + 2;
        }
    }
    return -1;
}

bool Ordered(std::span<const Joint> joints) noexcept {
    for (std::size_t i = 0; i < joints.size(); ++i) {
        const auto parent = joints[i].parent;
        if (parent < -1 || (parent >= 0 && static_cast<std::size_t>(parent) >= i)) return false;
    }
    return true;
}

bool Ancestor(std::int16_t parent, std::int16_t child, std::span<const Joint> joints) noexcept {
    if (parent < 0 || child <= parent || static_cast<std::size_t>(child) >= joints.size()) return false;
    for (auto joint = joints[child].parent; joint >= 0; joint = joints[joint].parent) {
        if (joint == parent) return true;
    }
    return false;
}

// Every finger hangs from this wrist in one chain of three.
bool GoodFingers(const FingerJoints& fingers, std::int16_t wrist, std::span<const Joint> joints) noexcept {
    return std::ranges::all_of(fingers, [&](const auto& finger) {
        const auto [first, middle, last] = finger;
        return Ancestor(wrist, first, joints) && Ancestor(first, middle, joints) && Ancestor(middle, last, joints);
    });
}

bool GoodSpine(const ArmJointMap& map, std::span<const Joint> joints) noexcept {
    const auto& [first, second, third, chest] = map.spine;
    return Ancestor(first, second, joints) && Ancestor(second, third, joints) && Ancestor(third, chest, joints) &&
           Ancestor(chest, map.indices[0], joints) && Ancestor(chest, map.indices[3], joints);
}

bool GoodClavicles(const ArmJointMap& map, std::span<const Joint> joints) noexcept {
    for (std::size_t side = 0; side < 2; ++side) {
        const auto at = map.clavicles[side], arm = map.indices[3 * side];
        if (map.spine.back() < 0 || at <= map.spine.back() || arm <= at || static_cast<std::size_t>(arm) >= joints.size() ||
            joints[at].parent != map.spine.back() || joints[arm].parent != at) return false;
    }
    return map.clavicles[0] != map.clavicles[1];
}

bool GoodLegs(const ArmJointMap& map, std::span<const Joint> joints) noexcept {
    return Ancestor(map.hips, map.spine[0], joints) && std::ranges::all_of(map.legs, [&](const auto& leg) {
        return Ancestor(map.hips, leg[0], joints) && Ancestor(leg[0], leg[1], joints) && Ancestor(leg[1], leg[2], joints);
    });
}

std::optional<ArmJointMap> MapArms(std::span<const Joint> joints, std::uint32_t layout) noexcept {
    std::array<int, kMaxJoints> roles;
    ArmJointMap map{layout, static_cast<std::int32_t>(joints.size()), {-1, -1, -1, -1, -1, -1}};
    for (std::size_t i = 0; i < joints.size(); ++i) {
        std::array<char, kNameBytes> name;
        const std::string_view text{name.data(), JointName(joints[i].name, name)};
        roles[i] = ArmRole(text);
        if (text == "jntlb000shoulder") map.clavicles[0] = static_cast<std::int16_t>(i);
        if (text == "jntrb000shoulder") map.clavicles[1] = static_cast<std::int16_t>(i);
        if (text.starts_with("jntcb00") && text.substr(8) == "spine" && text[7] >= '2' && text[7] <= '5') {
            map.spine[static_cast<std::size_t>(text[7] - '2')] = static_cast<std::int16_t>(i);
        }
        if (text == "jntcb001hips") map.hips = static_cast<std::int16_t>(i);
        if (text.starts_with("jntlb10") || text.starts_with("jntrb10")) {
            constexpr std::array parts{std::string_view{"0leg"}, std::string_view{"1leg"}, std::string_view{"2foot"}};
            const auto part = std::ranges::find(parts, text.substr(7)) - parts.begin();
            if (part < 3) map.legs[text[3] == 'l' ? 0 : 1][static_cast<std::size_t>(part)] = static_cast<std::int16_t>(i);
            if (text.substr(7) == "3toe") map.toes[text[3] == 'l' ? 0 : 1] = static_cast<std::int16_t>(i);
        }
        const bool left = text.starts_with("jntlh");
        const int finger = left || text.starts_with("jntrh") ? FingerRole(text.substr(5)) : -1;
        if (finger < 0) continue;
        const auto place = std::div(finger, 3);
        map.fingers[left ? 0 : 1][static_cast<std::size_t>(place.quot)][static_cast<std::size_t>(place.rem)] = static_cast<std::int16_t>(i);
    }
    for (std::size_t i = 0; i < joints.size(); ++i) {
        const int wrist = roles[i];
        if (wrist != 2 && wrist != 5) continue;
        std::int16_t elbow = -1;
        for (auto at = joints[i].parent; at >= 0; at = joints[at].parent) {
            if (roles[at] == wrist - 1 && elbow < 0) elbow = at;
            if (roles[at] != wrist - 2 || elbow < 0) continue;
            if (map.indices[wrist] >= 0) return {};  // two complete chains on the same side
            map.indices[wrist] = static_cast<std::int16_t>(i);
            map.indices[wrist - 1] = elbow;
            map.indices[wrist - 2] = at;
            break;
        }
    }
    if (map.indices[2] < 0 || map.indices[5] < 0) return {};
    for (std::size_t side = 0; side < map.fingers.size(); ++side) {
        if (!GoodFingers(map.fingers[side], map.indices[3 * side + 2], joints)) map.fingers[side] = kNoFingers;
    }
    if (!GoodSpine(map, joints)) map.spine.fill(-1);
    if (!GoodClavicles(map, joints)) map.clavicles.fill(-1);
    if (!GoodLegs(map, joints)) {
        map.hips = -1;
        for (auto& leg : map.legs) leg.fill(-1);
    }
    for (std::size_t side = 0; side < map.toes.size(); ++side) {
        if (!Ancestor(map.legs[side][2], map.toes[side], joints)) map.toes[side] = -1;
    }
    return map;
}

bool GoodMap(const ArmJointMap& map, std::span<const Joint> joints) noexcept {
    const auto [ls, le, lw, rs, re, rw] = map.indices;
    const auto fingers = [&](std::size_t side, std::int16_t wrist) {
        return map.fingers[side] == kNoFingers || GoodFingers(map.fingers[side], wrist, joints);
    };
    const auto toes = [&](std::size_t side) { return map.toes[side] < 0 || Ancestor(map.legs[side][2], map.toes[side], joints); };
    return Ancestor(ls, le, joints) && Ancestor(le, lw, joints) && Ancestor(rs, re, joints) && Ancestor(re, rw, joints) &&
           fingers(0, lw) && fingers(1, rw) && toes(0) && toes(1) && (map.spine[0] < 0 || GoodSpine(map, joints)) &&
           (map.clavicles[0] < 0 || GoodClavicles(map, joints)) && (map.hips < 0 || GoodLegs(map, joints));
}

bool Finite(core::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

std::optional<core::Vec3> ModelPoint(std::int16_t index, std::span<const Joint> joints,
                                    std::span<const LocalTransform> local) noexcept {
    core::Vec3 point{};
    for (auto at = index; at >= 0; at = joints[at].parent) {
        const auto& transform = local[at];
        const auto q = transform.orientation;
        const float norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (!(norm > 0.99f && norm < 1.01f) || !Finite(transform.scale) || !Finite(transform.translation)) return {};
        point = transform.translation + core::Rotate({q.x / norm, q.y / norm, q.z / norm, q.w / norm},
                  {point.x * transform.scale.x, point.y * transform.scale.y, point.z * transform.scale.z});
        if (!Finite(point)) return {};
    }
    return point;
}

}  // namespace

std::optional<ArmPoseTables> ResolveArmPoseTables(const void* signature_match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!base || reinterpret_cast<Address>(signature_match) != base + 0x27D670) return {};
    const ArmPoseTables tables{base + 0x312F898, base + 0x3233158, base + 0x344B558};
    if (!IsPrimaryTable(tables.model, base + 0x41F01D0, 0x3E0) || !IsPrimaryTable(tables.player, base + 0x434B600, 0x57C0) ||
        !IsPrimaryTable(tables.skeleton, base + 0x60562D0, 0xA0)) return {};
    return tables;
}

bool IsPrimaryArmModel(const void* model, const ArmPoseTables& tables, const void* player) noexcept {
    return OwnerOf(reinterpret_cast<Address>(model), tables, true, player) != 0;
}

std::uintptr_t PlayerOf(const void* model, const ArmPoseTables& tables) noexcept {
    return OwnerOf(reinterpret_cast<Address>(model), tables);
}

core::Vec3 BodyFrame::Direction(core::Vec3 world) const noexcept {
    const auto along = [&](core::Vec3 axis) { return world.x * axis.x + world.y * axis.y + world.z * axis.z; };
    return {along(right), along(forward), along(up)};
}

core::Vec3 BodyFrame::Point(const std::array<double, 3>& world) const noexcept {
    return Direction({static_cast<float>(world[0] - position[0]), static_cast<float>(world[1] - position[1]),
                      static_cast<float>(world[2] - position[2])});
}

std::optional<BodyFrame> ReadBodyFrame(const void* model, const ArmPoseTables& tables) noexcept {
    const auto owner = PlayerOf(model, tables);
    if (!owner) return {};
    return ReadEntityFrame(reinterpret_cast<const void*>(owner));
}

std::optional<BodyFrame> ReadEntityFrame(const void* entity) noexcept {
    const auto address = reinterpret_cast<Address>(entity);
    if (!address || address > UINTPTR_MAX - kEntityTransform) return {};
    return ReadWorldFrame(address + kEntityTransform);
}

std::optional<BodyFrame> ReadWorldFrame(std::uintptr_t address) noexcept {
    struct {
        std::array<double, 3> position;
        std::array<core::Vec3, 3> axes;
    } transform;
    if (!ReadMemory(address, &transform, sizeof transform.position + sizeof transform.axes)) return {};
    const auto& [right, forward, up] = transform.axes;
    const auto unit = [](core::Vec3 axis) { return std::abs(core::Length(axis) - 1) < 0.001f; };
    if (!unit(right) || !unit(forward) || !unit(up) || !(core::Length(core::Cross(right, forward) - up) < 0.002f) ||
        !std::ranges::all_of(transform.position, [](double value) { return std::isfinite(value); })) return {};
    return BodyFrame{transform.position, right, forward, up};
}

namespace {
// The joints of a whole skeleton, each after its parent.
struct Joints {
    std::unique_ptr<std::array<Joint, kMaxJoints>> all{new (std::nothrow) std::array<Joint, kMaxJoints>};
    std::span<const Joint> Read(Address address, Address table) noexcept {
        SkeletonFields skeleton{};
        if (!all || !address || !table || !ReadMemory(address, skeleton) || skeleton.table != table || skeleton.count <= 0 ||
            skeleton.capacity < skeleton.count || static_cast<std::size_t>(skeleton.count) > kMaxJoints) return {};
        const auto joints = std::span<const Joint>(*all).first(static_cast<std::size_t>(skeleton.count));
        return ReadMemory(skeleton.joints, all->data(), joints.size_bytes()) && Ordered(joints) ? joints : std::span<const Joint>{};
    }
};

void AddBelow(std::span<const Joint> joints, int root, JointSet& set) noexcept {
    for (std::size_t i = 0; i < joints.size(); ++i) {
        const auto parent = joints[i].parent;
        if (static_cast<int>(i) == root || (parent >= 0 && set[static_cast<std::size_t>(parent)])) set.set(i);
    }
}
}  // namespace

std::optional<HeadJoints> ReadHeadJoints(std::uintptr_t address, std::uintptr_t skeleton_table) noexcept {
    Joints storage;
    const auto joints = storage.Read(address, skeleton_table);
    HeadJoints result;
    JointSet spine;
    for (std::size_t i = 0; i < joints.size(); ++i) {
        std::array<char, kNameBytes> name;
        const std::string_view text{name.data(), JointName(joints[i].name, name)};
        if (!text.starts_with("jntcb")) continue;
        if (text.ends_with("spine")) spine.set(i);
        if (result.head < 0 && text.ends_with("head")) result.head = static_cast<int>(i);
    }
    if (result.head < 0) return {};
    int root = result.head;
    for (int up = joints[root].parent; up >= 0 && !spine[static_cast<std::size_t>(up)]; up = joints[up].parent) root = up;
    AddBelow(joints, result.head, result.all);
    AddBelow(joints, root, result.neck);
    return result;
}

std::optional<HandJoints> ReadHandJoints(std::uintptr_t address, std::uintptr_t skeleton_table) noexcept {
    Joints storage;
    const auto joints = storage.Read(address, skeleton_table);
    if (joints.empty()) return {};
    HandJoints result{joints.size()};
    struct Side {
        int clavicle = -1, upper = -1, elbow = -1, wrist = -1;
    };
    std::array<Side, 2> sides;
    for (std::size_t i = 0; i < joints.size(); ++i) {
        std::array<char, kNameBytes> name;
        const std::string_view text{name.data(), JointName(joints[i].name, name)};
        const int joint = static_cast<int>(i);
        if (text.starts_with("jntlb") || text.starts_with("jntrb")) {
            auto& [clavicle, upper, elbow, wrist] = sides[text[3] == 'l' ? 0 : 1];
            const int role = ArmRole(text);
            if (text.substr(5) == "000shoulder") clavicle = joint;
            if (role >= 0) (role % 3 == 0 ? upper : role % 3 == 1 ? elbow : wrist) = joint;
        }
        if ((text.starts_with("jntlh") || text.starts_with("jntrh")) && FingerRole(text.substr(5)) >= 0)
            result.fingers[text[3] == 'l' ? 0 : 1].set(i);
    }
    if (sides[0].wrist < 0 && sides[1].wrist < 0) return {};
    const auto below = [&](int root, JointSet& set) { AddBelow(joints, root, set); };
    for (std::size_t side = 0; side < 2; ++side) {
        const auto [clavicle, upper, elbow, wrist] = sides[side];
        if (wrist >= 0) {
            below(elbow >= 0 ? elbow : wrist, result.forearm[side]);
            below(clavicle >= 0 ? clavicle : upper >= 0 ? upper : elbow >= 0 ? elbow : wrist, result.arm[side]);
        }
        result.fingers[side] &= result.forearm[side];
    }
    return result;
}

std::optional<std::size_t> FindJoint(std::uintptr_t skeleton, std::uintptr_t skeleton_table, const JointId& id) noexcept {
    Joints storage;
    if (id == JointId{}) return {};
    const auto joints = storage.Read(skeleton, skeleton_table);
    const auto at = std::ranges::find(joints, id, &Joint::id);
    if (at == joints.end()) return {};
    return static_cast<std::size_t>(at - joints.begin());
}

std::uintptr_t PlayerModel(std::uintptr_t player) noexcept {
    Address model = 0;
    return player && ReadMemory(player + kPlayerPrimaryModel, model) ? model : 0;
}

std::uintptr_t ModelSkeleton(std::uintptr_t model) noexcept {
    std::uint32_t active = 0;
    PoseFields pose{};
    return model && ReadMemory(model + kActive, active) && active <= 1 && ReadMemory(model + kPoseStart + kPoseStride * active + 0x20, pose)
               ? pose.skeleton : 0;
}

std::optional<core::Pose> ReadModelJoint(std::uintptr_t model, int joint) noexcept {
    std::uint32_t active = 0;
    PoseFields pose{};
    ModelTransform m;
    if (!model || joint < 0 || static_cast<std::size_t>(joint) >= kMaxJoints || !ReadMemory(model + kActive, active) || active > 1 ||
        !ReadMemory(model + kPoseStart + kPoseStride * active + 0x20, pose) || !pose.model || pose.model_end < pose.model ||
        (pose.model_end - pose.model) / sizeof m <= static_cast<std::size_t>(joint) ||
        !ReadMemory(pose.model + static_cast<std::size_t>(joint) * sizeof m, m)) return {};
    const core::Vec3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]}, at{m[3], m[7], m[11]};
    const auto unit = [](core::Vec3 axis) { return std::abs(core::Length(axis) - 1) < .01f; };
    if (!unit(x) || !unit(y) || !unit(z) || !(core::Length(core::Cross(x, y) - z) < .02f) || !std::isfinite(core::Length(at))) return {};
    return core::Pose{core::FromAxes(x, y, z), at};
}

std::optional<core::Pose> ReadModelJoint(std::uintptr_t model, std::uintptr_t skeleton_table, const JointId& id) noexcept {
    const auto joint = FindJoint(ModelSkeleton(model), skeleton_table, id);
    return joint ? ReadModelJoint(model, static_cast<int>(*joint)) : std::nullopt;
}

struct ArmPoses::Copy {
    std::array<Joint, kMaxJoints> joints;
    std::array<LocalTransform, kMaxJoints> local;
    std::array<ModelTransform, kMaxJoints> model;
    std::array<core::Quat, kMaxJoints> turned;  // model-space orientation before the moves
    std::array<const core::RigidMove*, kMaxJoints> moves;
    std::array<std::optional<core::Quat>, kMaxJoints> wanted;  // the local orientation that a finger joint is given
    std::array<core::RigidMove, 2 * 3 * kFingers> bends;
};

ArmPoses::ArmPoses() noexcept = default;
ArmPoses::~ArmPoses() = default;

ArmPoses::Copy* ArmPoses::Storage() noexcept {
    if (!copy_) copy_.reset(new (std::nothrow) Copy);
    return copy_.get();
}

ArmRead ArmPoses::ReadPlayerArms(const void* model, const ArmPoseTables& tables, std::optional<ArmJointMap>& cache,
                                 std::optional<ArmPoseSample>& sample) noexcept {
    sample.reset();
    const auto address = reinterpret_cast<Address>(model);
    if (!OwnerOf(address, tables)) return ArmRead::OtherModel;
    std::uint32_t active = 0;
    if (!ReadMemory(address + kActive, active) || active > 1) return ArmRead::Unavailable;

    const Address pose_address = address + kPoseStart + kPoseStride * active + 0x20;
    PoseFields pose{};
    SkeletonFields skeleton{};
    if (!ReadMemory(pose_address, pose) || pose.state != 3 || !tables.skeleton || !ReadMemory(pose.skeleton, skeleton) ||
        skeleton.table != tables.skeleton || skeleton.count <= 0 || skeleton.capacity < skeleton.count ||
        static_cast<std::size_t>(skeleton.count) > kMaxJoints) return ArmRead::Unavailable;
    const auto count = static_cast<std::size_t>(skeleton.count);
    if (!Extent(pose.local, pose.local_end, count, sizeof(LocalTransform)) ||
        !Extent(pose.model, pose.model_end, count, sizeof(ModelTransform))) return ArmRead::Unavailable;

    auto* copy = Storage();
    if (!copy || !ReadMemory(skeleton.joints, copy->joints.data(), count * sizeof(Joint)) ||
        !ReadMemory(pose.model, copy->model.data(), count * sizeof(ModelTransform)) ||
        !ReadMemory(pose.local, copy->local.data(), count * sizeof(LocalTransform))) return ArmRead::Unavailable;
    const auto joints = std::span<const Joint>(copy->joints).first(count);
    if (!Ordered(joints)) return ArmRead::Unavailable;
    if (!cache || cache->layout != skeleton.layout || cache->joint_count != skeleton.count || !GoodMap(*cache, joints)) {
        cache = MapArms(joints, skeleton.layout);
    }
    if (!cache) return ArmRead::NoArmChain;

    ArmPoseSample result{*cache, {}};
    const auto read = [&](std::int16_t index, ArmJointPoint& out) {
        const auto point = ModelPoint(index, joints, copy->local);
        const auto& matrix = copy->model[index];
        if (!point || !std::ranges::all_of(matrix, [](float value) { return std::isfinite(value); })) return false;
        const core::Vec3 model_point{matrix[3], matrix[7], matrix[11]};
        out = {*point, model_point, core::Length(model_point - *point)};
        return std::isfinite(out.difference);
    };
    for (std::size_t i = 0; i < cache->indices.size(); ++i) {
        if (!read(cache->indices[i], result.joints[i])) return ArmRead::Unavailable;
    }
    for (std::size_t side = 0; side < result.hands.size(); ++side) {
        const auto& fingers = cache->fingers[side];
        if (fingers == kNoFingers) continue;
        ArmPoseSample::Hand hand;
        ArmJointPoint index, middle, little;
        bool complete = read(fingers[kIndexFinger][0], index) && read(fingers[kMiddleFinger][0], middle) &&
                        read(fingers[kLittleFinger][0], little);
        for (std::size_t finger = 0; finger < kFingers; ++finger) complete = complete && read(fingers[finger][2], hand.tips[finger]);
        if (!complete) continue;
        hand.index = index.model;
        hand.middle = middle.model;
        hand.little = little.model;
        result.hands[side] = hand;
    }

    if (cache->spine[0] >= 0) {
        std::array<core::Vec3, kSpineJoints> spine;
        bool complete = true;
        for (std::size_t i = 0; i < spine.size(); ++i) {
            ArmJointPoint point;
            if (!read(cache->spine[i], point)) {
                complete = false;
                break;
            }
            spine[i] = point.model;
        }
        if (complete) result.spine = spine;
        if (complete && cache->clavicles[0] >= 0) {
            for (std::size_t i = 0; i < result.sockets.size(); ++i) {
                ArmJointPoint root;
                if (read(cache->clavicles[i], root) && root.difference < .005f) result.sockets[i] = root.model;
            }
        }
        if (complete && cache->hips >= 0) {
            ArmPoseSample::Legs legs;
            const auto part = [&](std::int16_t joint, core::Vec3& at) {
                ArmJointPoint point;
                complete = complete && read(joint, point);
                at = point.model;
            };
            part(cache->hips, legs.hips);
            for (std::size_t side = 0; side < 2; ++side) {
                for (std::size_t i = 0; i < 3; ++i) part(cache->legs[side][i], legs.joints[side][i]);
            }
            for (std::size_t side = 0; side < 2; ++side) {
                ArmJointPoint toe;
                if (cache->toes[side] >= 0 && read(cache->toes[side], toe)) legs.toes[side] = toe.model;
            }
            if (complete) result.legs = legs;
        }
    }

    PoseFields after{};
    std::uint32_t current = 0;
    if (!ReadMemory(address + kActive, current) || current != active || !ReadMemory(pose_address, after) || after != pose ||
        !OwnerOf(address, tables)) return ArmRead::Unavailable;
    sample = result;
    return ArmRead::Sampled;
}

namespace {

float Norm(core::Quat q) noexcept { return std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); }

core::Quat Unit(core::Quat q) noexcept {
    const float norm = Norm(q);
    return {q.x / norm, q.y / norm, q.z / norm, q.w / norm};
}

// A displacement expressed in the moved parent's basis, including any scale.
std::optional<core::Vec3> InParent(const ModelTransform& parent, core::Vec3 delta) noexcept {
    const core::Vec3 x{parent[0], parent[4], parent[8]}, y{parent[1], parent[5], parent[9]}, z{parent[2], parent[6], parent[10]};
    const auto yz = core::Cross(y, z);
    const float det = core::Dot(x, yz);
    if (!(std::abs(det) > 1.e-6f)) return {};
    const core::Vec3 local{core::Dot(delta, yz), core::Dot(delta, core::Cross(z, x)), core::Dot(delta, core::Cross(x, y))};
    const auto result = local * (1 / det);
    if (!Finite(result)) return {};
    return result;
}

// Rows of three axes and a translation, as the native converter stores them.
ModelTransform Moved(const ModelTransform& from, const core::RigidMove& move) noexcept {
    ModelTransform to;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        const auto turned = core::Rotate(move.rotation, {from[axis], from[axis + 4], from[axis + 8]});
        to[axis] = turned.x;
        to[axis + 4] = turned.y;
        to[axis + 8] = turned.z;
    }
    const auto point = core::Apply(move, {from[3], from[7], from[11]});
    to[3] = point.x;
    to[7] = point.y;
    to[11] = point.z;
    return to;
}

}  // namespace

bool ArmPoses::PosePlayerBody(const void* model, const ArmPoseTables& tables, const ArmJointMap& map, const BodyMoves& moves) noexcept {
    const auto& arms = moves.arms;
    const auto address = reinterpret_cast<Address>(model);
    std::uint32_t active = 0;
    PoseFields pose{};
    SkeletonFields skeleton{};
    if (!OwnerOf(address, tables) || !ReadMemory(address + kActive, active) || active > 1 ||
        !ReadMemory(address + kPoseStart + kPoseStride * active + 0x20, pose) || pose.state != 3 ||
        !ReadMemory(pose.skeleton, skeleton) || skeleton.table != tables.skeleton || skeleton.layout != map.layout ||
        skeleton.count != map.joint_count || skeleton.count <= 0 || skeleton.capacity < skeleton.count ||
        static_cast<std::size_t>(skeleton.count) > kMaxJoints) return false;
    const auto count = static_cast<std::size_t>(skeleton.count);
    auto* copy = Storage();
    if (!copy || !Extent(pose.local, pose.local_end, count, sizeof(LocalTransform)) ||
        !Extent(pose.model, pose.model_end, count, sizeof(ModelTransform)) ||
        !ReadMemory(pose.local, copy->local.data(), count * sizeof(LocalTransform)) ||
        !ReadMemory(skeleton.joints, copy->joints.data(), count * sizeof(Joint)) ||
        !ReadMemory(pose.model, copy->model.data(), count * sizeof(ModelTransform))) return false;
    const auto joints = std::span<const Joint>(copy->joints).first(count);
    if (!Ordered(joints) || !GoodMap(map, joints)) return false;
    // Every joint takes a fresh move from its parent below. Only finger targets are sparse between frames.
    std::fill_n(copy->wanted.begin(), count, std::nullopt);
    // Only separate the chest from the two named sockets when both links are still there.
    const bool separate = moves.spine && map.clavicles[0] >= 0;
    const bool lower = moves.lower && moves.spine && map.hips >= 0;
    std::array<std::optional<core::RigidMove>, 2> sleeves{moves.clavicles, moves.clavicles};
    JointSet shifted;  // joints that leave the place their parent carries them to
    std::size_t bent = 0;
    for (std::size_t side = 0; side < arms.size(); ++side) {
        if (!arms[side]) continue;
        const float glide = core::Length(arms[side]->shoulder_glide);
        if (!(glide <= ArmMove::kFarthestGlide)) return false;
        const auto& turn = arms[side]->socket_turn;
        if (turn && (!separate || !(std::abs(Norm(*turn) - 1) <= 1.e-5f &&
                                   turn->w >= std::cos(ArmMove::kMaximumTurn / 2) - 1.e-6f))) return false;
        if (separate && (glide > 1.e-5f || turn)) {
            auto move = sleeves[side].value_or(moves.spine->back());
            if (turn) {
                // Turn the sleeve about its own root after the chest has carried it.
                const auto& m = copy->model[map.clavicles[side]];
                const core::Vec3 root{m[3], m[7], m[11]};
                if (!Finite(root)) return false;
                move = {core::Multiply(*turn, move.rotation), root, core::Apply(move, root) - root};
            }
            move.move = move.move + arms[side]->shoulder_glide;
            sleeves[side] = move;
        }
        if (!arms[side]->fingers || map.fingers[side] == kNoFingers) continue;
        for (std::size_t finger = 0; finger < kFingers; ++finger) {
            for (std::size_t joint = 0; joint < 3; ++joint) {
                const auto at = static_cast<std::size_t>(map.fingers[side][finger][joint]);
                auto held = copy->local[at].orientation;
                if (side == 1 && finger == kIndexFinger && joint && arms[side]->trigger > 0) {
                    // The native grip locates the finger on each weapon. Add a short pull at the two X hinges,
                    // keeping the knuckle, the wrist and all other fingers where the game put them.
                    const float half = (joint == 1 ? .09f : .05f) * arms[side]->trigger;
                    held = core::Multiply(held, {std::sin(half), 0, 0, std::cos(half)});
                }
                copy->wanted[at] = core::Between(held, (*arms[side]->fingers)[finger][joint], arms[side]->own);
            }
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto parent = copy->joints[i].parent;
        const auto* inherited = parent < 0 ? nullptr : copy->moves[parent];
        const auto above = parent < 0 ? core::Quat{} : copy->turned[parent];
        copy->turned[i] = core::Multiply(above, copy->local[i].orientation);
        copy->moves[i] = inherited;
        // A joint can move away from where its parent takes it: the sleeve when the collar moves back under a look down, or the
        // waist and the legs of a body that is made taller. Attachments compose the local chain again. Give it the same origin.
        const auto leaves = [&](const core::RigidMove& move) {
            copy->moves[i] = &move;
            const auto& m = copy->model[i];
            const core::Vec3 at{m[3], m[7], m[11]};
            const auto delta = core::Apply(move, at) - (inherited ? core::Apply(*inherited, at) : at);
            if (!(core::Length(delta) > 1.e-5f)) return true;
            const auto offset = parent < 0 ? std::optional(delta) : InParent(copy->model[parent], delta);
            if (!offset) return false;
            auto& local = copy->local[i].translation;
            local = local + *offset;
            shifted.set(i);
            return Finite(local);
        };
        const auto index = static_cast<std::int16_t>(i);
        for (std::size_t joint = 0; moves.spine && joint < kSpineJoints; ++joint) {
            if (map.spine[joint] != index) continue;
            const bool original = moves.clavicles && !separate && joint + 1 == kSpineJoints;
            const auto& move = original ? *moves.clavicles : (*moves.spine)[joint];
            if (!lower) copy->moves[i] = &move;
            else if (!leaves(move)) return false;
        }
        if (lower && index == map.hips && !leaves(moves.lower->hips)) return false;
        for (std::size_t leg = 0; lower && leg < map.legs.size(); ++leg) {
            for (std::size_t part = 0; part < 3; ++part) {
                if (index == map.legs[leg][part] && !leaves(moves.lower->legs[leg][part])) return false;
            }
        }
        for (std::size_t side = 0; side < arms.size(); ++side) {
            const bool socket = separate && sleeves[side] && index == map.clavicles[side];
            if (!socket && !arms[side]) continue;
            if (socket || index == map.indices[3 * side]) {
                const auto& move = socket ? *sleeves[side] : arms[side]->ik.upper;
                if (!moves.spine || !inherited) copy->moves[i] = &move;
                else if (!leaves(move)) return false;
            } else if (index == map.indices[3 * side + 1]) {
                if (!leaves(arms[side]->ik.forearm)) return false;
            } else if (index == map.indices[3 * side + 2]) {
                if (!leaves(arms[side]->ik.hand)) return false;
            }
        }
        const auto parent_turn = inherited ? core::Multiply(inherited->rotation, above) : above;
        if (copy->wanted[i]) {
            const core::Vec3 at{copy->model[i][3], copy->model[i][7], copy->model[i][11]};
            const auto wanted = core::Multiply(parent_turn, *copy->wanted[i]);
            auto& bend = copy->bends[bent++];
            bend = {Unit(core::Multiply(wanted, core::Conjugate(copy->turned[i]))), at, inherited ? core::Apply(*inherited, at) - at : core::Vec3{}};
            copy->moves[i] = &bend;
        }
        if (!copy->moves[i]) continue;
        copy->model[i] = Moved(copy->model[i], *copy->moves[i]);
        if (!std::ranges::all_of(copy->model[i], [](float value) { return std::isfinite(value); })) return false;
        if (copy->moves[i] == inherited) continue;
        // The joint where a move starts carries it in local space, so composing the pose again gives the same arm.
        const auto q = core::Multiply(core::Conjugate(parent_turn), core::Multiply(copy->moves[i]->rotation, copy->turned[i]));
        if (const float norm = Norm(q); !(norm > 0.9f && norm < 1.1f)) return false;
        copy->local[i].orientation = Unit(q);
    }
    bool written = false;
    for (std::size_t i = 0; i < count; ++i) {
        if (!copy->moves[i]) continue;
        if (!Write(pose.model + i * sizeof(ModelTransform), &copy->model[i], sizeof(ModelTransform)) ||
            !Write(pose.local + i * sizeof(LocalTransform), &copy->local[i].orientation, sizeof(core::Quat))) return false;
        if (shifted[i] &&
            !Write(pose.local + i * sizeof(LocalTransform) + offsetof(LocalTransform, translation),
                   &copy->local[i].translation, sizeof(core::Vec3))) return false;
        written = true;
    }
    return written;
}

}  // namespace decima
