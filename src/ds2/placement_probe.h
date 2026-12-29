#pragma once

#include <cstddef>
#include <string_view>

#include "decima/gun_aim.h"

namespace ds2 {

void ObservePlacement(std::uint64_t now, std::uintptr_t player, const decima::GunTables& tables);
bool PlacementCommand(std::string_view request, char* answer, std::size_t size);
void StopPlacementProbe();

}  // namespace ds2
