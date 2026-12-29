#pragma once

#include "decima/placement.h"
#include "decima/hand_state.h"

namespace decima {

using ConstructionSubmission = void(void* manager, void* information);
inline constexpr Signature kConstructionSubmission{
    "Construction manager queue insertion",
    "40 56 48 83 EC 20 48 89 6C 24 38 48 8D 71 60 48 8B E9 48 89 7C 24 40 48 8B CE 48 8B FA FF 15"};

using ConstructionFactory = void*(void* manager, void* information, void* entity);
inline constexpr Signature kConstructionFactory{
    "Construction manager structure factory",
    "48 8B C4 55 56 41 54 41 55 48 8D 68 B8 48 81 EC 28 01 00 00 49 8B F0 4C 8B EA 4C 8B E1 48 85 D2"};

bool WitnessedConstructionType(std::uint8_t category) noexcept;
struct ConstructionPayloadSample {
    std::uintptr_t table_rva;
    std::uint8_t category_byte;
    std::uint32_t number_word;
    bool descriptor;
    std::optional<Placement::Point> position, axis;
};
std::optional<ConstructionPayloadSample> ReadConstructionPayload(const void* information, const GunTables& tables) noexcept;
std::optional<std::uint32_t> ConstructionNumber(const void* information, const GunTables& tables,
                                                std::uint8_t category) noexcept;
std::optional<std::uint32_t> BuiltConstructionNumber(const void* structure, const GunTables& tables,
                                                     std::uint8_t category) noexcept;
std::optional<Placement::Point> BuiltPlacement(const void* structure, const void* entity, const GunTables& tables,
                                              std::uint8_t category) noexcept;
std::optional<Placement::Point> RegisteredBuiltPlacement(const void* structure, const void* entity, const GunTables& tables,
                                                        std::uint8_t category, std::uint32_t number) noexcept;

struct ClimbTarget {
    std::uintptr_t structure;
    std::uint64_t handle;
    std::uint32_t number;
    std::uint8_t category;
};
std::optional<ClimbTarget> CreatedClimbTarget(const void* structure, const GunTables& tables,
                                             std::uint8_t category) noexcept;
std::optional<ClimbTarget> AttachedFieldRope(std::uintptr_t player, const HandTables& hands,
                                            const GunTables& guns) noexcept;
bool ClimbingTarget(std::uintptr_t player, const HandTables& tables, const GunTables& guns,
                    ClimbTarget target) noexcept;

}  // namespace decima
