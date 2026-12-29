// Decode the four-byte pixels from a completed GPU readback. The row stride may include padding.
#pragma once

#include <cstdint>

#include "core/subtitles.h"

namespace render {

// The interface can leave alpha clear even on a letter. Count any channel, once per pixel.
inline constexpr std::uint32_t kTextPixels = 48;
inline constexpr std::uint8_t kTextThreshold = 24;
// One bit per pixel, starting with the lowest bit. The caller supplies a complete group of sixteen.
unsigned LitMask16(const std::uint8_t* pixels);
std::uint32_t NextDim(const std::uint8_t* row, std::uint32_t x, std::uint32_t width);
std::uint32_t NextLit(const std::uint8_t* row, std::uint32_t x, std::uint32_t width);

// Whether 8-bit pixels with alpha last in each four bytes hold something to read: a few dozen that are not see-through and
// not dark, by any of their four channels, as the game's interface draws its letters in the colour and may leave alpha clear.
bool HoldsText(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch);

// An isolated action with a thin rule through the button and lettering in the existing subtitle copy.
// Empty for ordinary speech, a second line or an uncertain shape. No text is synthesized.
core::PixelRect LowerPromptBox(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch);

// The box of a prompt in a band of 8-bit pixels with alpha last: the smallest rectangle around what is lit there, by the rule
// that tells text from nothing (any of the four channels above 24), with a twelfth of its height left around it on every
// side and kept inside the band. A stroke of lit pixels longer than half the band's height is the line the game draws
// through a prompt, so it is left out. A lone pixel with no lit neighbour within two rows and columns does not expand the
// box. Empty when fewer than kTextPixels remain. The optional verdict counts the whole band, like HoldsText, in the same pass.
core::PixelRect PromptBox(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch,
                          bool* holds_text = nullptr);

// A button in the narrow sample warrants a wider look. Only a full row can show the labels missing from the strip.
struct ChoiceMarks { bool button = false, detached = false; };
ChoiceMarks ScanChoice(const std::uint8_t* rows, std::uint32_t columns, std::uint32_t row_pitch,
                       const core::PixelRect& strip, std::uint32_t scene_width);

// A strong mark in the wide upper-left page distinguishes readable HUD from its coloured backdrop.
bool WristObjectiveAreaVisible(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch);

}  // namespace render
