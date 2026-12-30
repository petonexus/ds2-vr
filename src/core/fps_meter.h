// One sample per second for the optional in-game FPS overlay.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/panel_place.h"
#include "core/projection.h"

namespace core {

enum class FpsFrame { Missed, Submitted, Generated };  // Generated is also a successful submission.

struct FpsReading {
    std::uint16_t originals = 0, generated = 0, submitted = 0;
    // Publish a coherent reading in the same eight bytes, including the rolling display gap.
    std::uint16_t ready : 1 = 0, external : 1 = 0, peak_ms : 14 = 0;
    bool operator==(const FpsReading&) const = default;
};

class FpsMeter {
public:
    // A new pair starts at zero after a timing break. A repeat has no interval.
    void Observe(std::uint64_t now, std::uint64_t pairs, FpsFrame frame, bool external,
                 std::optional<std::int64_t> pair_gap_ns = {});
    FpsReading reading() const { return reading_; }

private:
    FpsReading reading_{};
    std::optional<std::uint64_t> start_;
    std::uint64_t last_ = 0, last_pairs_ = 0, baseline_ = 0, made_ = 0, sent_ = 0;
    std::array<std::uint16_t, 5> peaks_{};
    std::uint16_t current_ = 0;
    bool have_pair_ = false;
};

PanelPlane FpsCorner(const EyePair& eyes, const std::array<Frustum, 2>& fields, float aspect);

}  // namespace core
