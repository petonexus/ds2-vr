// What the game asks of its gamepad's two motors, taken where it hands it to Windows.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "core/live.h"
#include "core/rumble.h"

namespace ds2 {

// The game loads XInput itself, so before it did this finds nothing: call it again later. Does nothing once it worked.
void FollowMotors(const live::Host& host);
// The strongest since the last call, so no short kick is lost. Still when the game went quiet, whatever it asked last.
core::Motors TakeMotors(std::uint64_t now);
// rumble: what the game asked so far, as one line of JSON.
bool RumbleCommand(std::string_view request, char* answer, std::size_t size);
void StopRumble();

}  // namespace ds2
