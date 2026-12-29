// One cargo observation, and the JSON reply for a page of it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "decima/hand_cargo.h"
#include "ds2/cargo_motion_probe.h"

namespace ds2 {

struct CargoTraceSample {
    std::uint64_t tick, time_us;
    std::optional<decima::CargoPieceFrame> frame;
};
// Keep the hand clock for release matching and a monotonic timestamp for short flight intervals.
inline constexpr std::uint64_t kTraceMs = 12000, kTraceCadence = 30;
inline constexpr std::size_t kTraceRows = kTraceMs / kTraceCadence + 1, kTracePage = 128;
// Bound keys, separators, three uint64 values, three doubles and nine axes in the 64 KiB reply.
inline constexpr std::size_t kMaxTraceRow = 110 + 3 * 20 + 3 * 25 + 9 * 17;
static_assert(kTracePage * kMaxTraceRow + 12288 + 512 < 65536, "a cargo trace page must fit in one command reply");
struct PieceTrace {
    using Sample = CargoTraceSample;
    std::uint64_t serial, id, started;
    std::uintptr_t player;
    std::array<Sample, kTraceRows> samples{};
    std::size_t count = 0;
    std::optional<CargoThrow> release;
    std::uint64_t released_at = 0;
};

struct CargoTraceHead {
    std::string_view identity;
    std::uint64_t capture, offset, total, read_at, released_at;
};
std::string CargoTraceReply(const CargoTraceHead& head, std::span<const CargoTraceSample> samples,
                            const std::optional<CargoThrow>& release);

}  // namespace ds2
