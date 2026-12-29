#include "decima/scene_body.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kPlayers = 0x38, kOrdinal = 0x70, kEntityOfPlayer = 0x48;  // as in cargo_load.cpp, and what the scenes take of him
constexpr std::size_t kParameters = 0x56C8, kBound = 0x6204, kControl = 0x5720, kHiddenBy = 0x598;

struct Players {
    std::int32_t count;
    std::uint32_t reserved;
    Address data;
};

// The entity of the local player, as a scene looks him up.
Address LocalEntity(const SceneBodyTables& tables) noexcept {
    Address manager = 0, table = 0;
    Players list{};
    if (!ReadMemory(tables.manager_slot, manager) || !ReadMemory(manager, table) || table != tables.manager ||
        !ReadMemory(manager + kPlayers, list) || list.count < 0 || list.count > 64) return 0;
    for (std::int32_t i = 0; i < list.count; ++i) {
        Address player = 0, entity = 0;
        std::int32_t ordinal = 0;
        if (!ReadMemory(list.data + static_cast<std::size_t>(i) * sizeof player, player) || !ReadMemory(player + kOrdinal, ordinal)) return 0;
        if (ordinal == 0) return ReadMemory(player + kEntityOfPlayer, entity) ? entity : 0;
    }
    return 0;
}

// One of his components, when it is what it is taken for.
Address Component(Address entity, std::size_t at, Address wanted) noexcept {
    Address component = 0, table = 0;
    return ReadMemory(entity + at, component) && component && ReadMemory(component, table) && table == wanted ? component : 0;
}

core::Vec3 InWorld(const BodyFrame& frame, core::Vec3 way) noexcept { return frame.right * way.x + frame.forward * way.y + frame.up * way.z; }

std::optional<SceneBody::Trunk> TrunkOf(const BodyFrame& frame, core::Vec3 left, core::Vec3 right, core::Vec3 head) noexcept {
    const auto across = right - left, neck = head - (left + right) * .5f;
    const float width = core::Length(across), along = core::Dot(neck, across);
    if (!(width > .1f && width < 1)) return {};
    const auto side = across * (1 / width), upright = neck - side * (along / width);
    const float height = core::Length(upright);
    if (!(height > .05f && height < 1)) return {};
    const auto up = upright * (1 / height), to_head = InWorld(frame, head);
    return SceneBody::Trunk{{frame.position[0] + to_head.x, frame.position[1] + to_head.y, frame.position[2] + to_head.z},
                            InWorld(frame, side), InWorld(frame, core::Cross(up, side)), InWorld(frame, up)};
}

}  // namespace

std::optional<SceneBodyTables> ResolveSceneBodyTables(const void* evaluate) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto arms = ResolveArmPoseTables(evaluate);  // null at any other place than this build's
    if (!base || !arms) return {};
    return SceneBodyTables{base + 0x623DF40, base + 0x318A938, base + 0x3245590, base + 0x324B8D8, *arms};
}

std::optional<SceneBody> SceneBodyReader::Read(const SceneBodyTables& tables) noexcept {
    const auto entity = LocalEntity(tables), model = PlayerModel(entity);
    if (!entity || PlayerOf(reinterpret_cast<const void*>(model), tables.arms) != entity) return {};
    SceneBody body{reinterpret_cast<const void*>(entity)};
    std::uint8_t bound = 0;
    if (const auto parameters = Component(entity, kParameters, tables.parameters); parameters && ReadMemory(parameters + kBound, bound)) body.bound = bound == 1;
    std::uint64_t reasons = 0;
    const auto control = Component(entity, kControl, tables.control);
    body.hidden = !control || !ReadMemory(control + kHiddenBy, reasons) || reasons;

    if (const auto skeleton = ModelSkeleton(model); skeleton != skeleton_) {
        const auto joints = ReadHeadJoints(skeleton, tables.arms.skeleton);
        skeleton_ = skeleton, head_ = joints ? joints->head : -1;
    }
    std::optional<ArmPoseSample> arms;
    const auto frame = ReadBodyFrame(reinterpret_cast<const void*>(model), tables.arms);
    if (!frame || head_ < 0) return body;
    // The game keeps two poses and may have gone from one to the other while this one was read. Then the other one is there.
    for (int tries = 0; !arms && tries < 2; ++tries) poses_.ReadPlayerArms(reinterpret_cast<const void*>(model), tables.arms, map_, arms);
    if (!arms) return body;
    if (const auto head = ReadModelJoint(model, head_)) body.trunk = TrunkOf(*frame, arms->joints[0].model, arms->joints[3].model, head->position);
    return body;
}

}  // namespace decima
