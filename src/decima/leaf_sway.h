// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "decima/signatures.h"

namespace decima::leaf {

// Grass and bushes near the player are bent by the graphics card. The first pass of a picture leaves the bent shape in a store,
// and the later passes read it there, with that of the frame before for how far each leaf moved. The game keeps a place in the
// store for each kind of plant while it collects what its first view draws, and has none for another view: in the second eye
// these plants do not say that they moved. The two eyes must not share a place. Each writes its own slightly different shape, so
// the first eye would measure how far its leaves moved from the second eye's, and the upscaler smears what moves wrongly.
inline constexpr Signature kCollect{"Chunks of a placed mesh, first view",
    "48 89 6C 24 20 56 57 41 57 48 83 EC 40 8B 05 ?? ?? ?? ?? 41 8B E9"};
inline constexpr Signature kDraw{"Draw of placed meshes",
    "48 89 5C 24 08 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 70"};
inline constexpr Signature kConstants{"Constants of placed meshes",
    "40 53 55 56 57 41 57 48 81 EC 80 00 00 00 49 8B 40 70 49 8B D9 4C 8B 42 08"};

inline constexpr Signature kPlace{"Place in the store of bent shapes",
    "45 8D 48 FF 44 03 CA F0 44 01 49 0C 8B 41 14 90 41 03 C1 3B 41 08"};

using Collect = void(void* ring, void* chunks, void* item, std::uint32_t frame, std::int32_t view, const void* counts);
using Draw = void(void* gpu, const void* view, void* binding, const void* item, void* words, const void* arguments,
                  std::uintptr_t reserved, const void* counts);
// The seventh argument is a place on the stack that the function writes to.
using Constants = void(void* destination, const void* layout, const void* shader, void* words, const void* span,
                       std::uint32_t source, std::uintptr_t scratch);
// Below zero: no room.
using Place = std::int32_t(void* ring, std::uint32_t size, std::uint32_t align);

// How the constants find the bent shape: as the words of the draw say, or not at all.
inline constexpr std::uint32_t kAsWritten = 0, kNone = 2;

// A mesh in the renderer's list, the plants it draws, and the description it shares with every view.
inline constexpr std::size_t kItemMesh = 0x08, kItemPlants = 0x20, kItemCount = 0x28, kItemStride = 0x2C, kPlantPlace = 0x10;
inline constexpr std::uint64_t kPlantsAddress = (1ull << 54) - 1;
inline constexpr std::size_t kMeshFlags = 0x00, kMeshCorners = 0x08, kCornersCount = 0xC0, kMeshRing = 0x60;
inline constexpr std::size_t kMeshTimes = 0x78, kMeshTimesAt = 0x7A;  // how often each plant is drawn, or where the counts say it
inline constexpr std::uint32_t kMeshBends = 1u << 14, kMeshMany = 1u << 15;
inline constexpr std::uint32_t kMeshEach = 1u;  // every plant's record, which both eyes read, holds a place of its own
inline constexpr std::size_t kRingRoom = 0x08, kRingAsked = 0x10;  // for one frame, and what the frame before asked for
// What a draw is bound to: the shader's table, the technique and which of its variants.
inline constexpr std::size_t kBoundTable = 0x00, kBoundTechnique = 0x08, kBoundFirst = 0x0C, kBoundVariant = 0x10;
inline constexpr std::size_t kTableVariants = 0x10, kVariantSize = 0xA0, kVariantFlags = 0x4C;
inline constexpr std::uint32_t kVariantBends = 1u << 10;
inline constexpr std::size_t kViewFrame = 0x00, kWordNow = 0xF4, kWordBefore = 0xF8;
inline constexpr std::uint32_t kNowhere = 0xFFFFFF;

struct Shape {
    enum Kind : std::uint8_t { Still, Words } kind = Still;
    std::uint32_t now = 0, before = 0;  // for Words: what goes to kWordNow and kWordBefore
};

// Places of the second eye's own for the plants that the game bends in the first eye.
class Shapes {
public:
    // The first eye collected `item` for `frame`. Call after the game's own function, with what the game gave it.
    void Collected(void* ring, const void* item, std::uint32_t frame, const void* counts, Place* place) noexcept;
    // For the second eye's draw of `item`. One answer a frame: a plant must not change between two passes of one picture.
    // `writes`: this draw leaves the shape in the store. Plants for which none did so in the frame before get no place, for the
    // later passes would read what was never written there.
    Shape Second(const void* item, std::uint32_t frame, bool writes) noexcept;
    static bool Bends(const void* item) noexcept;
    static bool Writes(const void* binding) noexcept;

    struct Sum {
        std::uint32_t bent = 0, still = 0, full = 0, room = 0, asked = 0;  // plants of the second eye; then the store
        std::uint32_t late = 0;  // drawn for the second eye before the first eye's were collected
    };
    Sum Take() noexcept;  // since the last time

private:
    struct Note {
        std::uint64_t plants = 0;  // the mesh and where its first and last plant stand
        std::uint32_t collected = 0, answered = 0;
        bool was_collected = false, was_answered = false;
        bool wrote = false;  // in the frame of the answer
        std::uint32_t corners = 0, now = kNowhere, before = kNowhere;
        Shape answer;
    };
    static Shape Decide(const Note& note, std::uint32_t frame) noexcept;
    Note& Find(std::uint64_t plants, std::uint32_t frame) noexcept;  // takes the place of the oldest note when it is new
    bool Room(const void* ring, std::uint32_t frame, std::uint32_t size) noexcept;
    static constexpr std::size_t kNear = 8;  // notes that may hold the same plants
    std::mutex lock_;
    std::array<Note, 4096> notes_{};
    std::uint32_t asked_frame_ = 0, asked_ = 0, asked_before_ = 0;  // what this class asked of the store
    Sum sum_;
};

}  // namespace decima::leaf
