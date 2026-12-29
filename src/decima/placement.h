#pragma once

#include <array>
#include <optional>

#include "decima/gun_aim.h"

namespace decima {

// Read-only observations from the construction behavior, its imaginary entity and the native HUD.
struct Placement {
    using Point = std::array<double, 3>;
    struct Offer {
        std::uint16_t id = 0;
        std::uint8_t category = 0;
    };
    struct ProjectCommand {
        bool selectable = false;
        bool pending = false;
    };
    struct Menu {
        std::uint8_t cursor, previous, flags, count;
        std::array<Offer, 12> rows{};
        std::array<std::optional<ProjectCommand>, 12> commands{};
    };
    struct Input {
        std::uint8_t down, pressed, adjustment_down = 0, adjustment_pressed = 0;
        bool operator==(const Input&) const = default;
    };
    std::uint16_t tool, project;
    std::uint8_t state, category, preview_category;
    std::uint32_t fire_queue;
    bool preview_entity, visible, preview_requested;
    std::optional<std::uint32_t> restriction_mask;
    std::optional<bool> checks_weapon_readiness;
    static constexpr std::size_t kMarks = 59;
    std::optional<std::array<bool, kMarks>> refused_by;  // which of the game's own checks of the ground said no since it last said yes
    std::optional<std::uint8_t> ladder_variant;
    std::optional<float> angle;
    std::optional<Point> origin, entity_position, position, aim_target;
    std::uintptr_t preview = 0, information = 0;  // identities for the native submission reader
    std::array<Offer, 16> offers{};
    unsigned count = 0;
    std::optional<Menu> menu;
    std::optional<Input> input;
};

// Input bits in the observation: 0 ready, 1 use, 2 reload, 3 SelectBuilding.
std::optional<Placement> ReadPlacement(std::uintptr_t player, const GunTables& tables) noexcept;
// Only for a visible, unchanged preview. World right, forward, up, in that order.
std::optional<std::array<Placement::Point, 3>> PreviewAxes(const Placement& read) noexcept;
std::uintptr_t PlacementPreview(Gun gun, const GunTables& tables) noexcept;
std::uintptr_t VisiblePlacementPreview(Gun gun, const GunTables& tables) noexcept;
bool RegisteredConstructionEntity(const void* entity, const void* construction, const GunTables& tables) noexcept;
void* NativeProjectCommand(const GunTables& tables, std::uint16_t model) noexcept;

}  // namespace decima
