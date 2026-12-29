// How sharp textures are drawn: the game's own mip bias, and the extra one it adds and never sets. DS2 1.10.89.0. See the hook map
// row "Mip bias, view constants read".
#pragma once

#include <optional>

#include "decima/signatures.h"

namespace decima::mip {

// At the match an eight-byte `vmovss xmm0, [rip + displacement]` reads the game's bias, then an eight-byte
// `vaddss xmm1, xmm0, [rip + displacement]` adds the extra one; the sum goes to every view as `GlobalMipBias`.
inline constexpr Signature kBiasRead{
    "Mip bias, view constants read",
    "C5 FA 10 05 ?? ?? ?? ?? C5 FA 58 0D ?? ?? ?? ?? C5 FA 10 05 ?? ?? ?? ?? C5 FA 11 8B A4 00 00 00"};

// The game writes its bias every frame. With an upscaler (its modes 5, 7 and 8; a pair through DLSS is 8) it is log2 of the share
// drawn less 0.3, at least -1.5, so -0.3 at full size. A pair without DLSS is drawn at full size with no smoothing: 0. Nothing
// writes the extra one, which stays 0.
struct Biases {
    const float* game;
    float* extra;
};
std::optional<Biases> BiasesOf(const void* read) noexcept;

// NVIDIA's rule for DLSS is log2 of the drawn share less 1: 0.7 more than the game gives. Texture detail then matches the size the
// picture comes out at, not the smaller one it is drawn at.
inline constexpr float kDlssExtra = -0.7f;
// The same where a second DLSS makes the picture half as large again: at 80 % a texel is .75 of a pixel of that one already. log2 of 1 / 1.5 more was tried
// on 26 December 2026 with both eyes drawn: no more detail than two equal looks differ by, once the head turned.
// The game's bias is below this only while DLSS draws a smaller picture, or DLSS at full size (-0.3).
inline constexpr float kDlssAtMost = -0.1f;

// The extra bias for a frame: NVIDIA's while a pair goes through DLSS, none otherwise.
float WantedExtra(bool pair, float game) noexcept;

struct Values {
    float game, extra;
};
// Both as they are now. Nothing when either cannot be read.
std::optional<Values> Read(const Biases& biases) noexcept;

// Reads the game's bias and writes the extra one when it differs. The extra one it leaves, or nothing when it could not read or
// write.
std::optional<float> Hold(const Biases& biases, bool pair) noexcept;

}  // namespace decima::mip
