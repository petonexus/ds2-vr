// The main view can be lost even with a fresh first-person context. Keep the evidence from that builder call.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "ds2/head_pulse.h"

namespace ds2 {

struct MainViewSample {
    bool frustum;
    std::optional<std::uint64_t> route_age_ms;  // absent when the renderer has no route
    std::optional<bool> same_thread;            // absent when the head has no initial route
    std::int32_t producer;
    std::optional<std::uint64_t> submitted;     // absent outside a pair request
    const char* startup = nullptr;              // static reason from the first-camera check

    bool Stale() const noexcept { return route_age_ms && *route_age_ms > HeadPulse::kFreshnessMs; }
    bool Available() const noexcept {
        return frustum && route_age_ms && !Stale() && producer == 0 && same_thread.value_or(false);
    }

    // Only after the poll has taken the sample away from the camera.
    std::string Describe() const {
        const auto age = route_age_ms ? std::to_string(*route_age_ms) + " ms" + (Stale() ? " (stale)" : "") : "missing";
        const auto head = !same_thread ? "missing" : *same_thread ? "same thread" : "different thread";
        return std::string("VR: main view refused: frustum=") + (frustum ? "ok" : "missing") + ", renderer route=" + age +
               ", head route=" + head + ", producer=" + std::to_string(producer) +
               ", pairs submitted=" + (submitted ? std::to_string(*submitted) : "no request") +
               (startup ? std::string(", startup=") + startup : "");
    }
};

class MainViewWatch {
public:
    static constexpr unsigned kTold = 40;

    // Keep the first refusal until the next poll, even if the next camera is already good.
    bool Accept(const MainViewSample& sample) noexcept {
        if (sample.Available()) return true;
        if (!pending_ && told_ < kTold) {
            pending_ = sample;
            ++told_;
        }
        return false;
    }
    std::optional<MainViewSample> Take() noexcept { return std::exchange(pending_, std::nullopt); }

private:
    unsigned told_ = 0;
    std::optional<MainViewSample> pending_;
};

}  // namespace ds2
