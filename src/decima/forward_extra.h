// The items the game draws at a reduced size: its translucents and particles of techniques 27 ("half"), 30 ("quarter") and
// 29 ("extra"), which the technique-29 hologram of the headset's complaint may be one of. DS2 1.10.89.0, see the hook map.
#pragma once

#include <cstdint>

#include "decima/signatures.h"

namespace decima {

// Draws the items of one view that a downscaled forward pass is given. It is the loop of that pass, called once for each view
// that has items, from the pass's draw. It takes twelve arguments: the renderer in RCX, the view's record in RDX, the GPU
// context in R8, the fourth (R9) is not read, and the eight on the stack are, in order, four it only passes on, the list of
// items (ninth), the number of them (tenth, an int in a slot of eight) and two more it passes on. The answer is not read
// by the one caller, which keeps nothing in a volatile register across it, but a hook gives rax back as it was.
using DownscaledForwardDraw = std::uint64_t(void* renderer, void* view, void* gpu, void*, void*, void*, void*, void*, const void* items,
                                            std::uint64_t count, void*, void*);
inline constexpr Signature kDownscaledForwardDraw{"Downscaled forward draw: item loop",
                                                  "40 55 56 41 56 41 57 48 8D AC 24 A8 DE FF FF B8 58 22 00 00"};

// The three techniques the loop tests for, in the order it tests them: an item with more than one bit is the first of these.
enum class Technique : std::uint8_t { None, Half, Quarter, Extra };

// Which of the three an item's descriptor says it is, from the technique mask the descriptor holds.
Technique TechniqueOf(std::uint64_t mask) noexcept;

// What a call of the loop is about to draw for one view.
struct ExtraForwardDraw {
    std::int32_t view = -1;                           // the view's number: 0 for the first eye or a flat game's one view; -1 when unread
    std::uint32_t items = 0;                          // in the list, as the call says
    std::uint32_t half = 0, quarter = 0, extra = 0;   // of them, those it takes as technique 27, 30 and 29 (it may still skip their parts)
    std::uint32_t unread = 0;                         // of them, those whose technique could not be read
    std::uint32_t width = 0, height = 0;              // the extra target, which technique 29 draws into; 0 when unread
};

// What the loop is given, read before it runs and never written: the first `count` items at `items`, the view's record and the
// renderer that holds the extra target's size. Reads at most kMaxItems items; the rest count as unread. A count under 1 is none.
inline constexpr std::uint32_t kMaxItems = 1 << 16;
ExtraForwardDraw ReadExtraForwardDraw(const void* renderer, const void* view, const void* items, std::int32_t count) noexcept;

}  // namespace decima
