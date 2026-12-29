#pragma once

#include <string_view>

#include "core/live.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartConstructionWitness(const live::Host& host, const decima::GunTables& tables);
void StopConstructionWitness();
bool ConstructionCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
