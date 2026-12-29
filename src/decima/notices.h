// The game's list of the lines that it writes on the screen, and whether a call comes in. Only the numbers beside each line are
// read: its text stays where it is.
#pragma once

#include <cstdint>
#include <optional>

#include "core/notice_pulse.h"

namespace decima {

// Two globals of the game, and the tables that the objects behind the first must have.
struct NoticeTables {
    std::uintptr_t parts, clock;  // the globals
    std::uintptr_t notices, call;
};
std::optional<NoticeTables> ResolveNoticeTables() noexcept;

// Nothing while the game changes the list, or when one part of it is not what it should be. Any thread.
std::optional<core::NoticeList> ReadNotices(const NoticeTables& tables) noexcept;

}  // namespace decima
