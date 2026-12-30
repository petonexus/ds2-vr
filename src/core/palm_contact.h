// Dev experiment, one free palm and one fixed planar face. The caller supplies a fresh surface in metres in the
// palm's space. There is no game geometry provider yet. Only the drawn glove may consume the correction.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "core/rumble.h"

namespace core {

struct PalmPlane {
    Vec3 point, outward;
    std::uint64_t space, sampled;
};

struct PalmVisual {
    Vec3 offset{};                  // add to the visual palm only, never to input, IK for interactions, or the view
    std::optional<Vec3> hit{};      // surface point at first contact during this step, before sliding
    Tick entered{};                 // proposed low-priority cue, not sent to a controller
};

class PalmContact {
public:
    static constexpr float kRadius = .04f, kLimit = .12f;
    static constexpr std::uint64_t kFreshMs = 50, kGapMs = 100, kReleaseMs = 80;

    // The space changes on a camera switch, teleport, load or recenter. free_on_foot excludes any other hand action.
    // After losing tracking, only a local overlap on the front of the wall can place the palm. No sweep or cue survives.
    PalmVisual Follow(std::uint64_t now, std::uint64_t space, std::optional<Vec3> palm, bool free_on_foot,
                      const std::optional<PalmPlane>& face) {
        if (!free_on_foot || !space || !palm || !std::isfinite(Length(*palm))) {
            *this = {};
            return {};
        }
        if (space != space_ || now < last_ || now - last_ > kGapMs || (tracked_ && Length(*palm - *tracked_) > .45f)) *this = {};
        const auto previous = tracked_;
        tracked_ = palm;
        space_ = space;
        last_ = now;

        if (!face || face->space != space || face->sampled > now || now - face->sampled > kFreshMs ||
            !std::isfinite(Length(face->point)) || !(std::abs(Length(face->outward) - 1.f) < .001f)) {
            // Empty space is a valid starting sample for the next sweep. A rejected observation is not.
            if (face) tracked_.reset();
            offset_ = {};
            yielding_.reset();
            armed_ = false;
            return {};
        }
        const auto n = face->outward * (1.f / Length(face->outward));
        const auto from = previous ? *previous + offset_ : *palm;
        const float begin = Dot(from - face->point, n), end = Dot(*palm - face->point, n);
        if (end > kRadius) {
            offset_ = {};
            yielding_.reset();
            if (end >= kRadius + .01f) armed_ = true;
            return {};
        }

        // Never pull a hand back from the far side on a fresh observation. A first sample overlapping the near side
        // can still be placed locally, even with no movement.
        if (yielding_ || kRadius - end > kLimit) {
            if (!yielding_) yielding_ = now, release_ = offset_;
            const float t = std::min(1.f, float(now - *yielding_) / kReleaseMs);
            offset_ = release_ * (1.f - t * t * (3.f - 2.f * t));
            armed_ = false;
            return {offset_};
        }
        if (begin < 0 || (begin < kRadius - .0001f && end < 0)) {
            offset_ = {};
            armed_ = false;
            return {};
        }

        // The leading side of the swept sphere meets the plane at this fraction of the segment. Keep all the
        // remaining tangential travel. The contact point and the final palm centre are different for a sliding hand.
        const float part = begin > kRadius ? (begin - kRadius) / (begin - end) : 0.f;
        const auto centre = from + (*palm - from) * part;
        const auto hit = centre - n * Dot(centre - face->point, n);
        offset_ = n * (kRadius - end);
        const bool entering = previous && begin > kRadius && (armed_ || begin >= kRadius + .01f);
        armed_ = false;
        constexpr Tick cue{.16f, 12, 0, 0, 0, TickRank::Message};
        return {offset_, hit, entering ? cue : Tick{}};
    }

private:
    std::optional<Vec3> tracked_;
    Vec3 offset_{}, release_{};
    std::uint64_t space_ = 0, last_ = 0;
    std::optional<std::uint64_t> yielding_;
    bool armed_ = false;
};

}  // namespace core
