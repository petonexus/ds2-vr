// What the mod's hooks cost the game's threads, as the `time` command tells it.
#pragma once

#include <cstddef>
#include <string>

namespace ds2 {

// One JSON object: for each hook its calls, and the microseconds of the mod's own work in all, on average and at most.
std::string HookTimes();
void ResetHookTimes();
void CancelCardSample();
// `time` and `time reset` for hooks. `time card start`, `time card stop`, then `time card` for the GPU.
// Stop closes the window. Its pending lists arrive only as the game keeps drawing.
bool TimeCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
