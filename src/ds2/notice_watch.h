// The left wrist's tick for a message, a call or a danger of the game, and how many lines of each kind came.
#pragma once

#include <cstdint>
#include <string>

#include "core/notice_pulse.h"
#include "core/rumble.h"

namespace ds2 {

// Once per session frame, on the session's thread. Looks at the game's list ten times a second.
core::Tick NoticeTick(std::uint64_t now);
// Whether the notice that is on the screen now is one that the player wants in the corner. On the session's thread.
bool WantsNoticeNow(core::NoticeWish wish, std::uint64_t now);
// Numbers only. What a line says is never read, so it cannot get here.
std::string NoticesJson();

}  // namespace ds2
