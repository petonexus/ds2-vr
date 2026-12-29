#pragma once
#include <span>
#include <string>

#include "loader/identify.h"
#include "loader/log.h"

namespace ds2vr {

using StartFn = bool (*)(Log&);

// Identifies the executable at `exe_path` by size and SHA-256, says in the log what it found, and calls `start` for a
// known build only. Changes nothing in the process and throws nothing. Returns whether `start` ran and
// said that it did something.
bool RunStartup(const std::wstring& exe_path, std::span<const Build> builds, Log& log, StartFn start);

}  // namespace ds2vr
