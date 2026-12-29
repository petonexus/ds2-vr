#pragma once

#include <string_view>

#include "core/gear_list.h"
#include "core/live.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartPccSelection(const live::Host& host, const decima::GunTables& tables);
void StopPccSelection();
bool PccProjectsAvailable(std::uintptr_t player);
std::uint8_t PccActiveCategory(std::uintptr_t player);  // zero unless the PCC is held and a project is chosen
core::GearList PccProjectWheel(std::uintptr_t player, unsigned page);
bool RequestPccProject(std::uintptr_t player, std::uint16_t model, bool aiming);
bool PccCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
