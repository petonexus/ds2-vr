#include "ds2/marker_probe.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "core/json.h"
#include "ds2/steering.h"
#include "ds2/view_report.h"

namespace ds2 {

std::string MarkersJson(const decima::MissionMarks& marks, bool mission, const std::optional<decima::BodyFrame>& body) {
    if (marks.state != decima::MarkState::Ready) {
        return core::Json().Add("ok", false).Add("why", marks.state == decima::MarkState::Changed
            ? "the list changed while it was read" : "no list of mission marks of the game's to read").Text();
    }
    std::string rows = "[";
    for (const auto& mark : marks.mine) {
        const std::array<double, 3> place{mark.place[0], mark.place[1], mark.place[2]};
        core::Json row;
        row.Add("kind", mark.kind).Add("category", mark.category).Add("task", mark.task).Raw("place", views::Numbers(place)).Add("radius", mark.radius);
        if (body) {
            const auto at = body->Point(place);
            row.Add("m", std::hypot(at.x, at.y, at.z)).Add("left", std::atan2(-double{at.x}, double{at.y}) * 180 / std::numbers::pi);
        }
        if (rows.size() > 1) rows += ", ";
        rows += row.Text();
    }
    return core::Json().Add("ok", true).Add("mission", mission).Add("used", marks.used).Add("mine", marks.mine.size())
        .Raw("marks", rows + ']').Text();
}

bool MarkersCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "markers") return false;
    static const auto tables = decima::ResolveMarkTables();
    const auto mission = tables ? decima::CurrentMission(tables->orders) : 0;
    const auto marks = tables ? decima::ReadMissionMarks(*tables, mission) : decima::MissionMarks{};
    std::snprintf(answer, size, "%s", MarkersJson(marks, mission != 0, PlayerBody()).c_str());
    return true;
}

}  // namespace ds2
