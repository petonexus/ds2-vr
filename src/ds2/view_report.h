// Copied camera samples. Serialization is kept off the native producer and consumer callbacks.
#pragma once

#include <windows.h>

#include <charconv>
#include <cmath>
#include <string>
#include <type_traits>

#include "decima/eye_records.h"
#include "decima/render_settings.h"
#include "decima/view_source.h"
#include "ds2/dual_view_trial.h"
#include "ds2/pico_input.h"

namespace ds2::views {

struct Route {
    DualViewFrame frame;
    std::uint64_t seen_ms;
    decima::ViewFrustum frustum;
    std::array<float, 16> projection;
    bool unjittered;
    unsigned stable = 0;

    // Require two distinct advances on the same, unmodified primary projection
    // before taking the first tracked head after the game has moved its lens.
    void ObservePrevious(const Route& before) {
        stable = 0;
        if (seen_ms < before.seen_ms || seen_ms - before.seen_ms > 80 ||
            frame.renderer != before.frame.renderer || frame.thread != before.frame.thread ||
            frame.viewport != before.frame.viewport || frame.sequence <= before.frame.sequence ||
            !SamePairProjection(frustum, projection, before.frustum, before.projection)) return;
        stable = before.stable ? 2 : 1;
    }
    bool changing() const { return stable < 2; }

    // Whether the camera that a head was given to has another lens now. `ours`: this picture was built with that head, or one
    // before it was. Until then the game still shows what it built earlier, with the lens of a zoom that settles.
    bool Left(const Route& first, bool ours) const {
        return ours && !SamePairProjection(frustum, projection, first.frustum, first.projection);
    }
};

struct PairTrial {
    std::string_view state = "idle";
    std::uint64_t deadline = 0, sequence = 0;
    decima::EyeRecordBuilders builders{};
    std::optional<decima::ProducedCamera> left, right;
    std::optional<decima::RenderSettings> settings;
    std::int32_t flags = 0;
    std::int64_t tick = 0;
    std::optional<Route> route;
    std::optional<PicoInput> pico;

    // A camera retry can only help a fresh sample taken on a supported, fixed renderer profile.
    bool RetryBuilder(std::uint64_t now) const {
        return state == "builder refused" && sequence && tick > 0 && route && now < deadline && settings &&
               decima::StereoRenderSettings(*settings).has_value();
    }
};

struct Observation {
    DWORD thread;
    std::int64_t tick;
    std::optional<decima::SourceViews> views;
};

struct Report {
    std::uint64_t calls = 0;
    std::uint64_t single_views = 0;
    std::uint64_t multiple_views = 0;
    std::uint64_t read_failures = 0;
    std::optional<Observation> last;
};

struct HeadInput {
    std::uint64_t id, serial;  // lease and exact pose, zero serial when a pose has faded
    decima::FrustumCopy frustum;
    decima::ViewFrustum neutral;
    bool stale, fading;
};

struct Construction {
    std::int32_t producer_index = 0;
    DWORD thread = 0;
    std::int64_t tick = 0;
    std::uint64_t finished_ms = 0, sequence = 0, pulse = 0, head = 0;  // head: the serial of the head the camera took
    std::uint32_t builder_calls = 0;
    bool builder_succeeded = false, stale_head = false, fading_head = false;
    std::optional<decima::ViewFrustum> input, neutral;  // the game's own, and where the tracked head moves
    std::optional<decima::CameraState> built;
    std::optional<decima::ProducedCamera> produced;
};

struct BuildReport {
    std::uint64_t producers = 0, matched = 0, replaced = 0, unpaired = 0;
    std::optional<Construction> last;
};

template <typename T, std::size_t N>
std::string Numbers(const std::array<T, N>& values) {
    std::string out = "[";
    for (std::size_t i = 0; i < N; ++i) {
        if (i) out += ',';
        if constexpr (std::is_floating_point_v<T>) {
            if (!std::isfinite(values[i])) {
                out += "null";
                continue;
            }
        }
        char number[64];
        const auto converted = std::to_chars(number, number + sizeof(number), values[i]);
        out.append(number, converted.ptr);
    }
    return out + ']';
}

// The answers of `view` and `view build`.
std::string Describe(const Report& report, bool armed);
std::string Describe(const BuildReport& report, bool armed);

std::optional<bool> MatchesOutput(const Construction& sample);
std::string Describe(const Observation& observation);
std::string DescribeCamera(const decima::CameraState& camera);
std::string Describe(const Construction& sample);

// The answers of `view` and `view build`.
std::string Describe(const Report& report, bool armed);
std::string Describe(const BuildReport& report, bool armed);

// "null" for a missing value.
std::string DescribeEye(const std::optional<decima::ProducedCamera>& eye);
std::string DescribeSettings(const std::optional<decima::RenderSettings>& settings);
std::string DescribeOutput(const std::optional<decima::RenderOutput>& output);

}  // namespace ds2::views
