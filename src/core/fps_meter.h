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
    bool ready = false, external = false;
    bool operator==(const FpsReading&) const = default;
};

class FpsMeter {
public:
    void Observe(std::uint64_t now, std::uint64_t pairs, FpsFrame frame, bool external);
    FpsReading reading() const { return reading_; }

private:
    FpsReading reading_{};
    std::optional<std::uint64_t> start_;
    std::uint64_t last_ = 0, last_pairs_ = 0, baseline_ = 0, made_ = 0, sent_ = 0;
};

PanelPlane FpsCorner(const EyePair& eyes, const std::array<Frustum, 2>& fields, float aspect);

}  // namespace core
