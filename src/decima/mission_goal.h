// The map's long-term goal, and the next steps of the missions in progress as the game's own menu chooses them.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/wrist_orders.h"

namespace decima {

struct MissionTables {
    std::uintptr_t system_slot, active_slot, database_slot, context;
    std::uintptr_t system, active, goals, integer, database, goal, text;
};

enum class GoalState { Off, Tables, System, Database, Missing, Resource, Translation, Changed, Ready };

struct MissionGoal {
    GoalState state = GoalState::Off;
    std::array<char, 384> bytes{};
    std::string_view Text() const {
        if (state != GoalState::Ready || bytes.back()) return {};
        return bytes.data();
    }
    bool operator==(const MissionGoal&) const = default;
};

std::optional<MissionTables> ResolveMissionTables() noexcept;
MissionGoal ReadMissionGoal(const MissionTables& tables) noexcept;

struct MissionOrderTables {
    MissionTables mission;
    std::uintptr_t context, boolean, todo, persistent_todo, single_resource, multi_resource;
    std::array<std::uintptr_t, 3> dynamic_todos{};
    std::uintptr_t delivery_todo = 0;
    std::uintptr_t free_todo = 0, free_resource = 0, attributes = 0, extended_attributes = 0;
};

// Where the search for the menu's own line, the next step of the current mission, came to an end.
enum class StepState : std::uint8_t { Off, Tables, Store, None, Hidden, Aside, Task, Text, Changed, Ready };

// How that search went. Counts only, never an identity or any text of the game.
struct MissionStep {
    StepState state = StepState::Off;
    std::uint8_t type = 0;         // the game's kind of the mission chosen, or zero
    std::uint16_t missions = 0;    // in progress, of a kind the menu can choose
    std::uint16_t tasks = 0;       // of those missions
    std::uint16_t pending = 0;     // visible and still to do
    std::uint16_t authored = 0;    // facts with no live entry, answered by their authored value
    std::uint16_t unreadable = 0;  // missions, tasks or facts of an unknown type or with a broken link
    std::uint32_t reads = 0;       // calls into the system that both looks took, on the thread that shows the frames
    bool operator==(const MissionStep&) const = default;
};

std::optional<MissionOrderTables> ResolveMissionOrderTables() noexcept;
// A partial view, without an authoritative total or destination. IDs stay in the reader. The row marked current, if any, comes
// first and starts with the step the menu shows. `mission` gets the key of that row, from the same two looks, or zero.
std::vector<core::WristOrder> ReadMissionOrders(const MissionOrderTables& tables, MissionStep* step = nullptr,
                                                std::uint64_t* mission = nullptr);
// The key of the mission whose step the menu shows, for the reader of its marks alone (decima/mission_marker.h). Zero without one,
// or while it changes.
std::uint64_t CurrentMission(const MissionOrderTables& tables);

}  // namespace decima
