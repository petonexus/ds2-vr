#include "decima/construction_witness.h"

#include "decima/arm_pose.h"
#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uintptr_t kSelectorGlobal = 0xA1DED00;

struct ConstructionTables {
    std::uintptr_t structure;
    std::uintptr_t information;
};

bool IsType(const void* object, const GunTables& tables, std::uintptr_t expected) noexcept {
    std::uintptr_t table = 0;
    return object && tables.selector > kSelectorGlobal && ReadMemory(reinterpret_cast<std::uintptr_t>(object), table) &&
           table == tables.selector - kSelectorGlobal + expected;
}

ConstructionTables TablesFor(std::uint8_t category) noexcept {
    switch (category) {
    case 3: return {0x327F920, 0x32879B0};   // DSPost, DSPostCreationDescriptor
    case 10: return {0x3291740, 0x32868D0};  // DSLadder, DSLadderCreationDescriptor
    case 11: return {0x32860A0, 0x32808A0};  // DSFieldRope, DSFieldRopeCreationDescriptor
    case 12: return {0x32838E8, 0x327FC10};  // DSBridge, DSBridgeCreationDescriptor
    default: return {};
    }
}

std::uintptr_t Pointer(std::uintptr_t address) noexcept {
    std::uintptr_t result = 0;
    return ReadMemory(address, result) ? result : 0;
}

}  // namespace

bool WitnessedConstructionType(std::uint8_t category) noexcept { return TablesFor(category).structure != 0; }

std::optional<ConstructionPayloadSample> ReadConstructionPayload(const void* information, const GunTables& tables) noexcept {
    if (!information || tables.selector <= kSelectorGlobal) return {};
    const auto base = tables.selector - kSelectorGlobal;
    const auto at = reinterpret_cast<std::uintptr_t>(information);
    const auto table = Pointer(at);
    ConstructionPayloadSample sample{};
    if (!ReadMemory(at + 0x10, sample.category_byte) ||
        !ReadMemory(at + 0x6C, sample.number_word) || Pointer(at) != table) return {};
    if (table > base && table < tables.selector) sample.table_rva = table - base;
    sample.descriptor = sample.table_rva && sample.table_rva == TablesFor(sample.category_byte).information;
    if (sample.descriptor) {
        if (const auto frame = ReadWorldFrame(at + 0x18)) {
            sample.position = frame->position;
            sample.axis = Placement::Point{frame->right.x, frame->right.y, frame->right.z};
        }
        if (ConstructionNumber(information, tables, sample.category_byte) != sample.number_word) return {};
    }
    return sample;
}

std::optional<std::uint32_t> ConstructionNumber(const void* information, const GunTables& tables,
                                                std::uint8_t category) noexcept {
    const auto subtype = TablesFor(category).information;
    if (!subtype || !IsType(information, tables, subtype)) return {};
    const auto at = reinterpret_cast<std::uintptr_t>(information);
    std::uint8_t type = 0;
    std::uint32_t number = 0;
    if (!ReadMemory(at + 0x10, type) || type != category || !ReadMemory(at + 0x6C, number)) return {};
    return number;
}

std::optional<std::uint32_t> BuiltConstructionNumber(const void* structure, const GunTables& tables,
                                                     std::uint8_t category) noexcept {
    const auto table = TablesFor(category).structure;
    const auto at = reinterpret_cast<std::uintptr_t>(structure);
    std::uint8_t kind = 0;
    std::uint32_t number = 0;
    if (!table || !IsType(structure, tables, table) ||
        !ReadMemory(at + 0x28, kind) || kind != category ||
        !ReadMemory(at + 0x70, number) || number == UINT32_MAX) return {};
    return number;
}

std::optional<Placement::Point> RegisteredBuiltPlacement(const void* structure, const void* entity, const GunTables& tables,
                                                        std::uint8_t category, std::uint32_t number) noexcept {
    if (BuiltConstructionNumber(structure, tables, category) != number ||
        !RegisteredConstructionEntity(entity, structure, tables)) return {};
    return BuiltPlacement(structure, entity, tables, category);
}

std::optional<Placement::Point> BuiltPlacement(const void* structure, const void* entity, const GunTables& tables,
                                              std::uint8_t category) noexcept {
    const auto expected = TablesFor(category).structure;
    if (!expected || !IsType(structure, tables, expected)) return {};
    const auto world = ReadEntityFrame(entity);
    return world ? std::optional{world->position} : std::nullopt;
}

std::optional<ClimbTarget> CreatedClimbTarget(const void* structure, const GunTables& tables,
                                             std::uint8_t category) noexcept {
    if (category != 10 && category != 11) return {};
    const auto table = TablesFor(category).structure;
    if (!IsType(structure, tables, table)) return {};
    const auto address = reinterpret_cast<std::uintptr_t>(structure);
    ClimbTarget target{address, 0, 0, category};
    if (!ReadMemory(address + 0x68, target.handle) || !target.handle || target.handle == UINT64_MAX ||
        !ReadMemory(address + 0x70, target.number)) return {};
    return target;
}

std::optional<ClimbTarget> AttachedFieldRope(std::uintptr_t player, const HandTables& hands,
                                            const GunTables& guns) noexcept {
    const auto parameters = Pointer(player + 0x56C8);
    if (!parameters || Pointer(parameters) != hands.parameters) return {};
    const auto object = Pointer(parameters + 0xCB0);
    const auto identity = CreatedClimbTarget(reinterpret_cast<const void*>(object), guns, 11);
    std::uint32_t number = 0;
    if (!identity || !ReadMemory(parameters + 0xCB8, number) || number != identity->number ||
        Pointer(parameters + 0xCB0) != object || Pointer(player + 0x56C8) != parameters) return {};
    return identity;
}

bool ClimbingTarget(std::uintptr_t player, const HandTables& tables, const GunTables& guns,
                    ClimbTarget target) noexcept {
    const auto state = ReadHandState(player, tables);
    if (!state || guns.selector <= kSelectorGlobal) return false;
    if (target.category == 11 && OnRope(*state)) {
        const auto current = AttachedFieldRope(player, tables, guns);
        return current && current->structure == target.structure && current->number == target.number &&
               current->handle == target.handle;
    }
    if (target.category != 10 || !OnLadder(*state)) return false;
    const auto controller = Pointer(player + 0x5658);
    const auto actions = controller && Pointer(controller) == tables.controller ? Pointer(controller + 0x73A0) : 0;
    const auto plugin = actions ? Pointer(actions + 0xF8) : 0;
    constexpr std::uintptr_t kEludePlugin = 0x323EDA8;
    if (!plugin || Pointer(plugin) != guns.selector - kSelectorGlobal + kEludePlugin ||
        Pointer(plugin + 0x28) != controller || Pointer(plugin + 0x30) != player) return false;
    std::uint64_t active = 0;
    if (!ReadMemory(plugin + 0x5F0, active) || active != target.handle) return false;
    const auto* structure = reinterpret_cast<const void*>(target.structure);
    return BuiltConstructionNumber(structure, guns, target.category) == target.number &&
           ReadMemory(target.structure + 0x68, active) && active == target.handle;
}

}  // namespace decima
