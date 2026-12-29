// What each control of the hands does, for the Controls tab of the panel. The words are the table in docs/LIVE.md,
// turned into code by CMakeLists.txt when it configures, so they are written once.
#pragma once

#include <span>
#include <string_view>

namespace core {

struct ControlRow {
    std::string_view control, world, menu;
};

inline constexpr std::string_view kSituation = "Situation";  // the `world` of a row that is the title of those under it

std::span<const ControlRow> VrControls();

}  // namespace core
