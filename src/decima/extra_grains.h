// SPDX-License-Identifier: GPL-3.0-only
// Grains that the game makes out of its small extra picture (technique 29). On the card that picture is read right after the first view
// has drawn it. The processor asks for it with the game's own single view, before the eyes exist: other lens, other place in the picture,
// so the grains were born where that lens would have it, and what they form went along with the head.
//
// The size of a grain's point is made in that same preparation, once for all views: as a part of the picture's width and height, from the
// shape of the one view it is given. The left tile is half as wide as the whole target of the first eye, and so was each grain in it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/eye_records.h"
#include "decima/signatures.h"

namespace decima::grains {

inline constexpr Signature kPrepare{
    "ExtraGrainsPrepare", "48 8B C4 53 56 57 41 54 41 56 41 57 48 81 EC 88 01 00 00 C5 FB 10 82 40 04 00 00 C5 FB 10 8A 38 04 00 00"};
inline constexpr Signature kMake{
    "ExtraGrainsMake", "40 57 41 55 41 56 41 57 48 81 EC 58 0C 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 00 0C 00 00 80 B9 56 39 00 00 00"};
// Draws as many triangles as the card counted itself. Whether the numbers of the shader are bound already is the last argument.
inline constexpr Signature kDraw{
    "CountedIndexedDraw",
    "40 53 55 56 57 41 54 41 55 41 56 41 57 48 81 EC C8 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 B0 01 00 00 80 BC 24 48 02 00 00 00 4D 8B F1"};
using Prepare = void(void* system, const void* view);
using Make = void(void* system, void* gpu, const void* view, void* second_gpu);
using Draw = void(void* gpu, std::uint32_t topology, void* vertices, void* indices, const void* counts, std::uint32_t offset, std::uint64_t,
                  std::uint8_t bound);

// The view that will draw the extra picture first in this frame. `record` is the game's own view, just built.
void Track(const void* record, const FirstEye& eye, EyeRecordBuilders builders) noexcept;
void Reset() noexcept;

enum class Reason : std::size_t { Untracked, Record, Stamp, Built, Lent, Count };

// The view for one call: a private record of the first eye, or the given one whenever anything is not as expected.
class View {
public:
    View(const void* native, bool pair) noexcept;  // no pair is drawn: the given one
    const void* get() const noexcept { return reason_ == Reason::Lent ? lent_.bytes.data() : native_; }
    Reason reason() const noexcept { return reason_; }

private:
    EyeRecord lent_;
    const void* native_;
    Reason reason_{Reason::Untracked};
};

// The picture's size and that of a grain's point, the latter as parts of the picture: what the shader of the grains is given.
struct Point {
    float width, height, across, up;
    bool operator==(const Point&) const = default;
};

// The same point in a picture of another shape, or nothing when the shape is the same or makes no sense.
std::optional<Point> InPicture(const Point& made, std::int32_t width, std::int32_t height) noexcept;

// What the preparation left for the draws of this frame. `counts` tells them from every other draw.
struct Prepared {
    const void* counts;
    Point point;
};
std::optional<Prepared> ReadPrepared(const void* system) noexcept;

// For one draw: while it lives the shader is handed a private copy of its numbers, with the point of the picture that is drawn into.
// Only for a draw that binds them itself: the game copies them to the card before it returns. Its own numbers are not written to.
class DrawPoint {
public:
    DrawPoint(void* gpu, const Point& made) noexcept;
    DrawPoint(const DrawPoint&) = delete;
    DrawPoint& operator=(const DrawPoint&) = delete;
    ~DrawPoint();
    bool changed() const noexcept { return set_ != nullptr; }

private:
    static constexpr std::size_t kBlocks = 3, kMost = 4096;
    void* gpu_;
    void* set_{};  // the game's
    std::array<std::uintptr_t, 2 + kBlocks> own_{};  // the layout, the blocks, the pipeline
    std::array<std::byte, 16 + 16 + kMost> numbers_;  // the first bytes only bring the block to an even 16
};

}  // namespace decima::grains
