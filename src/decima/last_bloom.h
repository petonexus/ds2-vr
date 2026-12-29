// The game lays the bloom of each frame over the last one, at the place where the same view had it (`0x250B690`, `BloomOverLast`). It lets a light
// grow a little with each frame and fall at once, so a light that is not found in its last place stays small. Of eyes drawn in turn the last one
// is the other eye's, whose lens looks aside, and when the kind of a pair changes an eye finds its own in another part of the picture. So
// where each view left its bloom is remembered here, and the pass is told where to look.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "decima/signatures.h"

namespace decima::bloom {

inline constexpr Signature kLay{
    "BloomOverLast", "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 4C 89 60 20 41 55 41 56 41 57 48 81 EC E0 00 00 00 C5 FA 6F 0D ?? ?? ?? ?? C6 44 24 70 00 45 33 FF"};
using Lay = void(void* pass, const void* target, const void* now, const void* last, const void* record);
// The last thing that kLay calls: it draws, with the numbers that were set until then.
inline constexpr Signature kRunPass{
    "RunPostPass", "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B F2 49 63 F9 49 8B D0 48 8B D9 E8 ?? ?? ?? ?? 48 8B 8B 90 00 00 00"};
using RunPass = void(void* pass, const void* rect, const void* target, int shader, const void* part);
using SetNumbers = void(const void* const* where, std::uint64_t name, unsigned count, const float* numbers);
inline constexpr std::size_t kSetNumbersCall = 0x635;                                         // in kLay, `0x250BCC5`
inline constexpr std::array<unsigned char, 6> kBeforeNumbers{0x48, 0x89, 0x44, 0x24, 0x68, 0xE8};  // the call's first byte and what leads to it
SetNumbers* NumbersOf(const void* lay) noexcept;  // the one that kLay calls. Null when the call is not where it was

// Both in parts of the whole picture. The game gives the way aside in whole pixels, though its shader reads a part: its own rectangles begin at 0,
// so there it never shows. That is why moving a rectangle of the record leads nowhere (tried on 26 December, run S037).
struct Place {
    std::array<float, 4> way;    // by how much wider and higher, and how far to the right and down
    std::array<float, 4> range;  // no farther than this: left, top, right, bottom
};

enum class Found { Told, InPlace, Nowhere };

class Memory {
public:
    // Where the view of `record` finds the last bloom, and notes where it leaves its own. InPlace: where the game looks by itself.
    Found Look(const void* pass, const void* target, const void* record, Place& place) noexcept;
    void Reset() noexcept;

private:
    struct Laid {
        std::uint32_t frame;
        std::array<std::int32_t, 4> part;  // of the whole picture, in pixels
        float left, right;                 // of the lens, as the picture has it from its left edge to the right end of the part
        float width, height;               // of the whole picture. 0: nothing was laid
    };
    std::mutex lock_;
    std::array<Laid, 4> laid_{};
    std::size_t next_ = 0;
};

bool Tell(SetNumbers* set, const void* pass, const Place& place) noexcept;

}  // namespace decima::bloom
