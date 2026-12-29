// The game listens from its own camera, which the tracked head does not move. In first person it listens from the eyes.
#pragma once

#include <cstddef>
#include <string_view>

#include "core/live.h"

namespace ds2 {

void FollowListener(const live::Host& host);  // does nothing after the first time
// listener: from where the game listens, and where its sound engine was told the listener is. One line of JSON.
bool ListenerCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size);
void StopListener();

}  // namespace ds2
