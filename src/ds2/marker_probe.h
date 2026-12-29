// A look at the marks of the current mission, to compare them with those that the game itself shows in the world.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "decima/arm_pose.h"
#include "decima/mission_marker.h"

namespace ds2 {

// The answer of `markers`: one line of JSON. `mission`: whether the menu shows a step, whose marks these are. Without a body the
// marks have a place and no distance.
std::string MarkersJson(const decima::MissionMarks& marks, bool mission, const std::optional<decima::BodyFrame>& body);
// `markers`: how many records the game has in use, and those of the current mission. False for any other request.
bool MarkersCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
