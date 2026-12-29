#pragma once
#include "loader/log.h"

namespace ds2vr {

// Everything that happens once the executable is known: it finds every place the mod needs, or does nothing at all, and
// then runs the mod (run.h). `log` must live as long as the process. May never return; false when it did nothing at all.
bool Start(Log& log);

}  // namespace ds2vr
