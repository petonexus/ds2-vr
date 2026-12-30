// The game's own DLSS for a pair: a history, a jitter and a part of the pictures for each eye.
#pragma once

#include <cstdint>

#include "core/live.h"
#include "decima/eye_records.h"

namespace ds2 {

class DlssSourceScope;
struct PicoInput;
struct NativeDraw;

// Hooks the game's DLSS. When that cannot be, the log says why and pairs are drawn at full size without it.
void HookEyeDlss(const live::Host& host);
// Only after HookEyeDlss. Read the game's options without taking them over.
bool CanReplacePico(const PicoInput& sample);
// Gives the game its own options back. The host has removed the hooks.
void ForgetEyeDlss();

// All on the render thread, before the game's view consumer.
// Asks the host for a pair that is drawn smaller, for as long as RestEyeDlss does not take it back.
void AskForDlss();
bool ReplacePico(const PicoInput& sample);
void RestEyeDlss();
// Nothing leads from the pair before to the next one: its picture begins anew, and none is made between the two.
void RestartEyeDlss();
// Shifts both eyes as the game would shift its own view, and sends the end of this frame through DLSS one eye at a time.
// False when that cannot be.
bool SendEyesToDlss(const void* renderer, decima::EyeRecords& pair);
// For a frame without a pair: the game's own view, which is drawn smaller too while the renderer comes and goes. It takes the
// way of a pair, half by half. At its own size Streamline would make DLSS anew at every start of a pair, and never gives
// the memory of the one before back: 287 MB each time.
void SendViewToDlss(const void* source);
// With one eye drawn in turn: how often its larger DLSS did not go on from its own last picture. From any thread.
std::uint64_t LargerAnew();
DlssSourceScope UsePreparedEyeDlss(NativeDraw draw);

}  // namespace ds2
