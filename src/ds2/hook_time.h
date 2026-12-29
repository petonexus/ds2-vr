// What the mod's hooks cost the game's threads, as the `time` command tells it.
#pragma once

#include <cstddef>
#include <string>

namespace ds2 {

// One JSON object: for each hook its calls, and the microseconds of the mod's own work in all, on average and at most.
std::string HookTimes();
void ResetHookTimes();
// `time` and `time reset`. False for any other request.
bool TimeCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
