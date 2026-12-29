// The jump's own first-person gate. Asked only by the jump plugin, on the thread that updates it.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// The jump plugin's own "is blocked", in place of the shared PlayerAction is blocked: the helper asked with 1, then the
// flag SUBJECT_CAMERA and bits 0x200 and 0x400 of the word after it, read at [[action+0x50]+0x2A8]+0x5D0. No table holds it
// and its one caller is the jump plugin's pre-check (0xFED3C0, call at 0xFED49B). It answers "blocked" while SUBJECT_CAMERA
// is up, which is why no jump starts in first person. The mod runs it with SUBJECT_CAMERA down while it steers the camera.
inline constexpr Signature kJumpBlocked{
    "Jump action is blocked",
    "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 84 C0 75 ?? 48 8B 43 50 48 8B 80 A8 02 00 00 48 85 C0 74 ?? F6 80 D0 05 00 00 04"};

using ChooseJump = bool(void*);
inline constexpr Signature kChooseJump{
    "Jump plugin consumes a pending request",
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 40 48 8D B9 F0 03 00 00"};
inline constexpr std::uintptr_t kChooseJumpRva = 0xFEDC20;
// Only while the native consumer owns this exact local plugin.
std::optional<std::uint8_t> LocalJumpRequest(const void* plugin, const void* player) noexcept;
std::optional<std::uint16_t> LocalJumpChoice(const void* plugin, const void* player) noexcept;

}  // namespace decima
