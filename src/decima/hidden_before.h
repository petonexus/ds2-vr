// What the game takes for hidden behind something (DS2 1.10.89.0). It keeps one picture of depths for that, made from its first view alone,
// and tests the next frame against it with the lens that the first view's record says it had the frame before. A pair of eyes and an eye alone
// use different records for the first view, so at each change between the two that lens was another one than the picture was made with: for one
// frame far walls and trees were held as hidden and what lies behind them was shown (SEEN in his recording of 25 December, 5:27.4; the reason READ
// in the file, hook map, "What is hidden"; the mend unseen).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "decima/eye_records.h"
#include "decima/signatures.h"

namespace decima::hidden {

// Makes a view's culling object from its record, of which it keeps a copy inside. The fourth argument points into the record.
using Build = void(void* object, std::uint32_t flags, const void* record, const void* selector, const void* extra);
inline constexpr Signature kBuild{"Culling object from record",
    "4C 8B DC 49 89 5B 10 55 56 57 48 81 EC 70 01 00 00 C4 C1 78 29 73 D8"};

// Of a record: the number of its frame, and how its camera sees, now and in the frame before.
inline constexpr std::size_t kFrame = 0, kCamera = 0x430, kCameraBefore = 0x4C0, kCameraBytes = 0x90;

class FirstView {
public:
    // The record of the first view, just before its culling object is made. What to make it from instead: the same record, or `copy`, which says how
    // the first view really saw in the frame before. Only that: the motion of things is read from the record itself. One thread. `renderer`: whose first
    // view it is. Another one than before, as after a load, has a picture of depths of its own.
    const void* Of(const void* record, EyeRecord& copy, const void* renderer = nullptr) noexcept;
    void Reset() noexcept { *this = {}; }

private:
    struct Saw {
        std::uint32_t frame = 0;
        bool known = false;
        std::array<std::byte, kCameraBytes> camera{};
    };
    Saw now_{}, before_{};
    const void* renderer_ = nullptr;
};

}  // namespace decima::hidden
