// The marks that the game keeps ready for its missions: where the current goal is, whether or not the interface shows it. Read only.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/pose.h"
#include "decima/mission_goal.h"
#include "decima/view_source.h"

namespace decima {

struct MissionMark {
    std::array<float, 3> place{};  // in the world
    float radius = 0;              // of an area, in metres
    std::uint16_t kind = 0;        // 3 and 4 are places of a task; 4 is one of the last visible task, not of the menu's
    std::uint8_t category = 0;     // the game copies a radius for 1 and 3 alone
    std::int32_t task = 0;         // -1: the first task still to do, whose words the menu shows. Another one has its own number
    bool operator==(const MissionMark&) const = default;
};

// Changed: the game writes the whole list anew all the time, and two looks right after each other did not agree. Ask again.
enum class MarkState : std::uint8_t { Unreadable, Changed, Ready };

struct MissionMarks {
    MarkState state = MarkState::Unreadable;
    std::uint32_t used = 0;         // records in use, of any mission
    std::vector<MissionMark> mine;  // those of the mission asked for
    bool operator==(const MissionMarks&) const = default;
};

struct MarkTables {
    MissionOrderTables orders;  // for CurrentMission, and proof that this is the build whose types these are
    std::uintptr_t manager;     // the table of what keeps the marks
};
std::optional<MarkTables> ResolveMarkTables() noexcept;

// `mission` is a key of CurrentMission. Zero counts the records and names none.
MissionMarks ReadMissionMarks(const MarkTables& tables, std::uint64_t mission);
// The place of the task that the menu and the watch name first, the nearest to `from` if it has several. Empty without one.
std::optional<MissionMark> FirstTaskMark(const MissionMarks& marks, const std::array<double, 3>& from);
float MetresTo(const MissionMark& mark, const std::array<double, 3>& from);
// A place of the world from the game's level camera, in metres and OpenXR axes: right, up, and behind the camera.
core::Vec3 FromCamera(const ViewFrustum& camera, const std::array<float, 3>& place);
// The tracked look in the same camera axes, expressed as degrees clockwise from north. None at the vertical.
std::optional<unsigned> CompassHeading(const ViewFrustum& camera, core::Vec3 look);

}  // namespace decima
