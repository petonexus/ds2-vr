// The size of the game's picture, chosen by the mod. The game draws what the monitor and its settings allow, which is the
// desktop at most, and each eye of the headset gets half of that. With the size asked here the game sizes its picture
// anew, as it does when the player changes the resolution in a menu, and draws it at that size whatever the desktop.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "core/eye_size.h"
#include "core/live.h"
#include "ds2/pico_input.h"

namespace ds2 {

void StartRenderSize(const live::Host& host);
// The desktop's size again, as far as the mod can: the game applies it at its next tick, and if the mod is gone by then the
// game takes its own size anyway.
void StopRenderSize();

// Maximum number of 256-by-144 blocks for this session.
unsigned SessionBlocks(bool generation);

// Asks the game to draw its picture at this size (the sizes of core::PictureForEyes) and waits until the game has applied it.
// False when it cannot be asked: the game keeps the size it has. Asking the size already asked is done at once.
bool AskRenderSize(core::PictureSize size);
// Full dimensions only while the game and both swapchain buffers agree with the VR request.
std::array<std::int32_t, 2> ConfirmedRenderSize();
bool FitsNativeInput(const std::array<std::int32_t, 4>& view, float scale);
std::optional<PicoInput> SamplePicoInput();
std::optional<decima::dlss::OptionChange> BorrowPicoInput(const PicoInput& sample);
bool ConfirmPicoInput(const PicoInput& sample, const decima::dlss::OptionChange& loan);
void ForgetPicoInput(const PicoInput* canceled = nullptr);
// The desktop's size again. Does not wait.
void GiveBackRenderSize(bool exiting = false);

// `size`: what the game draws at, the size of its swapchain and the settings it holds, as it holds them. One line of JSON.
bool RenderSizeCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
