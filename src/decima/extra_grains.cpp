// SPDX-License-Identifier: GPL-3.0-only
#include "decima/extra_grains.h"

#include <cmath>
#include <cstring>
#include <mutex>

#include "decima/memory.h"

namespace decima::grains {
namespace {

constexpr std::size_t kCounts = 0x2498, kPoint = 0x2890;      // of the system
constexpr std::size_t kSet = 0xD48, kPicture = 0x1160;        // of a GPU context: what is bound for its draws, the edges it draws within
constexpr std::uintptr_t kTag = 0xF;                          // a block's address carries the number of its place
constexpr std::size_t kBlockSize = 4, kBlockData = 0x10;      // of a block of numbers

struct Tracked {
    const void* record{};
    std::uint32_t stamp{};  // the first number of a record: the game counts its frames there
    FirstEye eye{};
    EyeRecordBuilders builders{};
};

std::mutex g_lock;
Tracked g_tracked;

}  // namespace

void Track(const void* record, const FirstEye& eye, EyeRecordBuilders builders) noexcept {
    Tracked next{record, 0, eye, builders};
    if (!record || !ReadMemory(reinterpret_cast<std::uintptr_t>(record), next.stamp)) next = {};
    const std::lock_guard lock(g_lock);
    g_tracked = next;
}

void Reset() noexcept {
    const std::lock_guard lock(g_lock);
    g_tracked = {};
}

View::View(const void* native, bool pair) noexcept : native_(native) {
    if (!native || !pair) return;
    Tracked now;
    {
        const std::lock_guard lock(g_lock);
        now = g_tracked;
    }
    if (!now.record) return;
    reason_ = Reason::Record;
    if (native != now.record) return;
    reason_ = Reason::Stamp;
    std::uint32_t stamp{};
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(native), stamp) || stamp != now.stamp) return;
    reason_ = Reason::Built;
    if (const auto first = BuildFirstRecord(native, now.eye, now.builders)) lent_ = *first, reason_ = Reason::Lent;
}

std::optional<Point> InPicture(const Point& made, std::int32_t width, std::int32_t height) noexcept {
    if (width <= 0 || height <= 0 || !(made.width > 0) || !(made.height > 0)) return {};
    const float own = made.height * static_cast<float>(width) / static_cast<float>(height), by = made.width / own;
    if (!(by > .1f && by < 10) || std::abs(by - 1) < .01f) return {};
    return Point{own, made.height, made.across * by, made.up};
}

std::optional<Prepared> ReadPrepared(const void* system) noexcept {
    Prepared result{};
    const auto at = reinterpret_cast<std::uintptr_t>(system);
    if (!system || !ReadMemory(at + kCounts, result.counts) || !result.counts || !ReadMemory(at + kPoint, result.point)) return {};
    return result;
}

DrawPoint::DrawPoint(void* gpu, const Point& made) noexcept : gpu_(gpu) {
    const auto at = reinterpret_cast<std::uintptr_t>(gpu);
    std::array<std::int32_t, 4> edges{};
    void* set{};
    if (!ReadMemory(at + kPicture, edges) || !ReadMemory(at + kSet, set) || !set) return;
    const auto here = InPicture(made, edges[2] - edges[0], edges[3] - edges[1]);
    if (!here || !ReadMemory(reinterpret_cast<std::uintptr_t>(set), own_)) return;
    auto* const copy = reinterpret_cast<std::byte*>((reinterpret_cast<std::uintptr_t>(numbers_.data()) + kTag) & ~kTag);
    for (std::size_t i = 1; i <= kBlocks; ++i) {
        const auto block = own_[i] & ~kTag;
        std::uint32_t size{};
        if (!block || !ReadMemory(block + kBlockSize, size)) continue;
        size &= 0x7FFFFFFF;
        if (size < sizeof made || size > kMost || !ReadMemory(block, copy, kBlockData + size)) continue;
        for (std::size_t offset = kBlockData; offset + sizeof made <= kBlockData + size; offset += sizeof(float)) {
            if (std::memcmp(copy + offset, &made, sizeof made) != 0) continue;
            std::memcpy(copy + offset, &*here, sizeof *here);
            own_[i] = reinterpret_cast<std::uintptr_t>(copy) | (own_[i] & kTag);
            set_ = set;
            *reinterpret_cast<void**>(at + kSet) = own_.data();
            return;
        }
    }
}

DrawPoint::~DrawPoint() {
    if (set_) *reinterpret_cast<void**>(static_cast<std::byte*>(gpu_) + kSet) = set_;
}

}  // namespace decima::grains
