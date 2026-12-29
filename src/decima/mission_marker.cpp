#include "decima/mission_marker.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The system of the missions in progress (MissionTables::active) names its data, and the marks' manager lies inside that data. Its
// records are one array of fixed length: a record not in use stays where it is, with its bit down.
constexpr std::size_t kData = 0x10, kManager = 0x17C00, kRecords = 0x38, kStride = 0x90, kCount = 343;
constexpr std::size_t kPlace = 0x10, kUsed = 0x30, kCategory = 0x40, kKind = 0x42, kMission = 0x48, kRadius = 0x60, kTask = 0x70;

template <typename T>
T Field(const std::byte* record, std::size_t offset) noexcept {
    T value{};
    std::memcpy(&value, record + offset, sizeof value);
    return value;
}

MissionMarks Observe(const MarkTables& tables, std::uint64_t mission) {
    MissionMarks marks;
    Address active = 0, table = 0, data = 0, records = 0;
    if (!ReadMemory(tables.orders.mission.active_slot, active) || !ReadMemory(active, table) ||
        table != tables.orders.mission.active || !ReadMemory(active + kData, data) || !data ||
        !ReadMemory(data + kManager, table) || table != tables.manager ||
        !ReadMemory(data + kManager + kRecords, records)) return marks;
    std::vector<std::byte> pool(kCount * kStride);  // in one read, so that a rebuild has the least time to come between
    if (!ReadMemory(records, pool.data(), pool.size())) return marks;
    marks.state = MarkState::Ready;
    for (std::size_t i = 0; i < kCount; ++i) {
        const auto* record = pool.data() + i * kStride;
        if (!(Field<std::uint8_t>(record, kUsed) & 1)) continue;
        ++marks.used;
        if (!mission || Field<std::uint64_t>(record, kMission) != mission) continue;
        const MissionMark mark{Field<std::array<float, 3>>(record, kPlace), Field<float>(record, kRadius),
                               Field<std::uint16_t>(record, kKind), Field<std::uint8_t>(record, kCategory),
                               Field<std::int32_t>(record, kTask)};
        const bool sound = std::isfinite(mark.radius) &&
                           std::ranges::all_of(mark.place, [](float axis) { return std::isfinite(axis); });
        if (sound) marks.mine.push_back(mark);
    }
    return marks;
}

}  // namespace

std::optional<MarkTables> ResolveMarkTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto orders = ResolveMissionOrderTables();
    if (!base || !orders) return {};
    return MarkTables{*orders, base + 0x32A70B8};
}

MissionMarks ReadMissionMarks(const MarkTables& tables, std::uint64_t mission) {
    // Readers never take the game's locks. Drop a sample that changed across the two looks.
    auto marks = Observe(tables, mission);
    if (marks.state == MarkState::Ready && marks != Observe(tables, mission)) return {MarkState::Changed};
    return marks;
}

std::optional<MissionMark> FirstTaskMark(const MissionMarks& marks, const std::array<double, 3>& from) {
    std::optional<MissionMark> nearest;
    if (marks.state != MarkState::Ready) return nearest;
    for (const auto& mark : marks.mine) {
        if ((mark.kind != 3 && mark.kind != 4) || mark.task >= 0) continue;
        if (!nearest || MetresTo(mark, from) < MetresTo(*nearest, from)) nearest = mark;
    }
    return nearest;
}

float MetresTo(const MissionMark& mark, const std::array<double, 3>& from) {
    return static_cast<float>(std::hypot(mark.place[0] - from[0], mark.place[1] - from[1], mark.place[2] - from[2]));
}

core::Vec3 FromCamera(const ViewFrustum& camera, const std::array<float, 3>& place) {
    const core::Vec3 way{static_cast<float>(place[0] - camera.position[0]), static_cast<float>(place[1] - camera.position[1]),
                         static_cast<float>(place[2] - camera.position[2])};
    const auto along = [&](const std::array<float, 3>& axis) { return way.x * axis[0] + way.y * axis[1] + way.z * axis[2]; };
    return {along(camera.axis_right), along(camera.axis_up), -along(camera.axis_forward)};
}

std::optional<unsigned> CompassHeading(const ViewFrustum& camera, core::Vec3 look) {
    const auto along = [&](std::size_t axis) {
        return look.x * camera.axis_right[axis] + look.y * camera.axis_up[axis] - look.z * camera.axis_forward[axis];
    };
    const float east = along(0), north = along(1);
    if (!std::isfinite(east) || !std::isfinite(north) || std::hypot(east, north) <= .1f) return {};
    return static_cast<unsigned>(std::lround(std::atan2(east, north) * 180.f / std::numbers::pi_v<float>) + 360) % 360;
}

}  // namespace decima
