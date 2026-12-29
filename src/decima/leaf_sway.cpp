// SPDX-License-Identifier: GPL-3.0-only
#include "decima/leaf_sway.h"

#include <algorithm>
#include <cstring>

#include "decima/memory.h"

namespace decima::leaf {
namespace {

constexpr std::uint64_t kFrame = 0xFFF, kNowReady = 1ull << 12, kBusy = ~0ull;

template<class T>
T Field(const void* base, std::size_t at) noexcept {  // the game has read these for this very item just before
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(base) + at, sizeof value);
    return value;
}

const void* Mesh(const void* item) noexcept {
    return reinterpret_cast<const void*>(Field<std::uintptr_t>(item, kItemMesh) & ~std::uintptr_t{15});
}

std::uint64_t Mix(std::uint64_t sum, const void* data, std::size_t size) noexcept {
    for (std::size_t i = 0; i < size; ++i) sum = (sum ^ static_cast<const std::uint8_t*>(data)[i]) * 0x100000001B3ull;
    return sum;
}

// Zero when it cannot be told. The lists of the two eyes may lie in different places, so what counts is what stands in them.
std::uint64_t Plants(const void* item) noexcept {
    const auto mesh = reinterpret_cast<std::uintptr_t>(Mesh(item));
    const auto list = Field<std::uint64_t>(item, kItemPlants) & kPlantsAddress;
    const auto count = Field<std::uint16_t>(item, kItemCount), stride = Field<std::uint16_t>(item, kItemStride);
    std::array<std::byte, 48> first, last;
    if (!count || !list || !ReadMemory(list + kPlantPlace, first.data(), first.size()) ||
        (count > 1 && !ReadMemory(list + std::uint64_t{count - 1u} * stride + kPlantPlace, last.data(), last.size()))) return 0;
    if (count == 1) last = first;
    auto sum = Mix(0xCBF29CE484222325ull, &mesh, sizeof mesh);
    sum = Mix(Mix(Mix(sum, &count, sizeof count), first.data(), first.size()), last.data(), last.size());
    return sum ? sum : 1;
}

// How much the game asks of the store for these plants. Zero when it cannot be told.
std::uint32_t Size(const void* item, const void* counts, std::uint32_t corners) noexcept {
    const void* mesh = Mesh(item);
    std::uint32_t times = Field<std::uint32_t>(mesh, kMeshFlags) & kMeshMany ? Field<std::uint16_t>(mesh, kMeshTimes) : 1u;
    if (const auto at = Field<std::uint16_t>(mesh, kMeshTimesAt); at && counts)
        times = Field<std::uint32_t>(Field<const void*>(counts, 0), at * sizeof times);
    const auto size = 2ull * corners * std::max<std::uint64_t>(1, std::uint64_t{times} * Field<std::uint16_t>(item, kItemCount));
    return size <= kNowhere ? static_cast<std::uint32_t>(size) : 0;
}

}  // namespace

bool Shapes::Writes(const void* binding) noexcept {
    const auto technique = Field<std::uint32_t>(binding, kBoundTechnique);
    const void* table = Field<const void*>(binding, kBoundTable);
    const void* variants = table ? Field<const void*>(table, kTableVariants) : nullptr;
    const std::size_t variant = Field<std::uint8_t>(binding, kBoundFirst) + Field<std::uint32_t>(binding, kBoundVariant);
    return (technique == 2 || technique == 3) && variants && Field<std::uint32_t>(variants, variant * kVariantSize + kVariantFlags) & kVariantBends;
}

bool Shapes::Bends(const void* item) noexcept {
    const void* mesh = item ? Mesh(item) : nullptr;
    return mesh && Field<std::uint32_t>(mesh, kMeshFlags) & kMeshBends;
}

Shapes::Note& Shapes::Find(std::uint64_t plants, std::uint32_t frame) noexcept {
    const auto start = static_cast<std::size_t>((plants * 0x9E3779B97F4A7C15ull) >> 52);
    Note* oldest = nullptr;
    std::uint32_t most = 0;
    for (std::size_t i = 0; i < kNear; ++i) {
        auto& note = notes_[(start + i) % notes_.size()];
        if (note.plants == plants) return note;
        const auto age = !note.plants ? ~0u : std::min(note.was_collected ? frame - note.collected : ~0u, note.was_answered ? frame - note.answered : ~0u);
        if (!oldest || age > most) oldest = &note, most = age;
    }
    *oldest = Note{.plants = plants};
    return *oldest;
}

// The first eye goes first: its plants must not lose their places to the second eye's.
bool Shapes::Room(const void* ring, std::uint32_t frame, std::uint32_t size) noexcept {
    if (frame != asked_frame_) {
        asked_before_ = frame - asked_frame_ == 1 ? asked_ : 0;
        asked_ = 0;
        asked_frame_ = frame;
    }
    const std::uint64_t room = Field<std::uint32_t>(ring, kRingRoom), asked = Field<std::uint32_t>(ring, kRingAsked);
    const auto game = asked - std::min<std::uint64_t>(asked, asked_before_);
    sum_.room = static_cast<std::uint32_t>(room);
    sum_.asked = static_cast<std::uint32_t>(game);
    return game + game / 4 + asked_ + size < room;
}

void Shapes::Collected(void* ring, const void* item, std::uint32_t frame, const void* counts, Place* place) noexcept {
    if (!ring || !place || !Bends(item)) return;
    const void* mesh = Mesh(item);
    const auto state = Field<std::uint64_t>(mesh, kMeshRing);
    if (Field<std::uint32_t>(mesh, kMeshFlags) & kMeshEach || state == kBusy || !(state & kNowReady) || (state & kFrame) != (frame & kFrame)) return;
    const auto plants = Plants(item);
    std::uint32_t corners = 0;
    if (const auto part = Field<std::uintptr_t>(mesh, kMeshCorners)) ReadMemory(part + kCornersCount, corners);
    const auto size = Size(item, counts, corners);
    if (!plants || !size) return;
    const std::lock_guard guard(lock_);
    auto& note = Find(plants, frame);
    if (note.was_collected && note.collected == frame) return;
    // Only a shape that was written in the very frame before, in the place it had then, tells how far the leaves moved. Now and
    // then the second eye draws before the first eye's plants are collected. Then it wrote to the place of a frame earlier, and what
    // lies in the one it got too late is another plant's: every pixel seems to come from anywhere, and DLSS starts anew.
    const bool written = note.was_answered && note.answered == frame - 1 && note.wrote && note.answer.kind == Shape::Words &&
                         note.was_collected && note.collected == frame - 1 && (note.answer.now & kNowhere) == note.now;
    if (note.was_answered && note.answered == frame) ++sum_.late;
    const auto last = note.now;
    note.now = note.before = kNowhere;
    note.collected = frame;
    note.was_collected = true;
    note.corners = corners;
    if (!Room(ring, frame, size)) {
        ++sum_.full;
        return;
    }
    asked_ += size + 1;  // the game adds what the alignment may cost
    if (const auto at = place(ring, size, 2); at >= 0) {
        note.now = static_cast<std::uint32_t>(at) >> 1 & kNowhere;
        note.before = written ? last : note.now;  // one place for both: nothing moved but the camera
    }
}

Shape Shapes::Decide(const Note& note, std::uint32_t frame) noexcept {
    const auto age = frame - note.collected;
    if (!note.was_collected || age > 1 || note.now == kNowhere) return {};
    const auto top = (note.corners - 1) & 0xFFFFu;
    // A place one frame old is still whole, and better than a plant that falls back for a frame. Its shape is written over.
    return {.kind = Shape::Words, .now = (top & 0xFF) << 24 | note.now, .before = (top & 0xFF00) << 16 | (age ? note.now : note.before)};
}

Shape Shapes::Second(const void* item, std::uint32_t frame, bool writes) noexcept {
    if (!Bends(item)) return {};
    const auto plants = Plants(item);
    if (!plants) return {};
    const std::lock_guard guard(lock_);
    auto& note = Find(plants, frame);
    if (!note.was_answered || note.answered != frame) {
        const bool wrote = note.was_answered && note.answered == frame - 1 && note.wrote;
        note.answer = wrote ? Decide(note, frame) : Shape{};
        note.answered = frame;
        note.was_answered = true;
        note.wrote = false;
        ++(note.answer.kind == Shape::Words ? sum_.bent : sum_.still);
    }
    note.wrote = note.wrote || writes;
    return note.answer;
}

Shapes::Sum Shapes::Take() noexcept {
    const std::lock_guard guard(lock_);
    const auto sum = sum_;
    sum_ = {.room = sum.room, .asked = sum.asked};
    return sum;
}

}  // namespace decima::leaf
