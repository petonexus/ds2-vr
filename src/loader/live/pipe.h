// The channel tools talk through: \\.\pipe\ds2vr-<process>, for programs of the same Windows user on this computer.
#pragma once

#include <functional>
#include <string>

#include "loader/log.h"

namespace ds2vr {

// One request per connection, one line each way. `respond` is called from several workers, one request at a time on each.
// Returns only when the channel cannot be opened.
void ServePipe(const std::function<std::string(const std::string&)>& respond, Log& log);

}  // namespace ds2vr
