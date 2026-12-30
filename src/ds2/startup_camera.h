// A long first resize can outlive the last renderer observation. Reject that
// pose and pair as usual. A short, verified return can use a new lease without
// asking the game to switch into first person a second time.
#pragma once

#include <optional>
#include <utility>

#include "core/body_request.h"
#include "ds2/main_view_watch.h"
#include "ds2/view_report.h"

namespace ds2 {

class StartupCamera {
public:
    static constexpr auto kUnavailable = "the main perspective view is unavailable";

    // Called only for a failed main view. Never keep the previous pose or its name.
    const char* Reject(HeadPulse& head, const MainViewSample& sample, const DualViewTrial& trial,
                       std::uint64_t now, bool first_camera) {
        // Allow only the next freshness interval. A prolonged absence still waits for the menu guard.
        if (!first_camera || head.id() != 1 || !sample.Stale() || *sample.route_age_ms > 2 * HeadPulse::kFreshnessMs ||
            !sample.frustum || sample.producer || !sample.same_thread.value_or(false) || sample.submitted != 0 ||
            !trial.requested() || !trial.headset() || !trial.leased() || !trial.dlss() ||
            trial.submitted()) {
            head.Cancel(kUnavailable);
            return first_camera ? "outside first resize" : "camera not confirmed";
        }
        // The XR thread can stall with the renderer. Preserve only the old sequence
        // number. LostView drops the target, and Check stays closed until a new packet.
        waiting_ = 0;
        if (!head.TrackedInContext(now)) {
            waiting_ = head.StalledSerial(now, *sample.route_age_ms);
            if (!waiting_) {
                head.Cancel(kUnavailable);
                return "tracking not confirmed";
            }
        }
        id_ = head.id();
        at_ = now;
        advancing_ = 0;
        head.LostView(kUnavailable);
        return waiting_ ? "waiting for fresh XR" : "current XR";
    }

    bool Owns(std::uint64_t id) const { return id_ && id_ == id; }

    // An expired lease cannot consume this packet as a pose. It only proves that
    // tracking resumed after the refusal. The new lease needs its own first pose.
    void Expired(const HeadPacket& packet, std::uint64_t now) {
        if (waiting_ && Owns(packet.id) && packet.pose && packet.serial > waiting_ &&
            packet.tick >= at_ && packet.tick <= now && now - at_ <= core::kLensCheckMs) waiting_ = 0;
    }

    // The new lease is not yet evidence of a tracked pose or a submitted pair.
    void Renewed(std::uint64_t owner, std::uint64_t now) {
        if (!Owns(owner)) return;
        renewed_ms_ = now - at_;
        id_ = 0;
    }
    std::optional<std::uint64_t> Take() { return std::exchange(renewed_ms_, std::nullopt); }

    // Only the renderer sees every view. The headset may miss both the first
    // stable advance and a later resize that invalidates it between two polls.
    void Observe(const views::Route* route, const DualViewTrial& trial, std::uint64_t now) {
        if (!id_ || now < at_ || now - at_ > core::kFirstCameraCheckMs) return;
        if (!route || !route->stable || !trial.restored() || trial.releasing()) {
            advancing_ = 0;
        } else if (route->stable == 1) {
            advancing_ = now - at_ <= core::kLensCheckMs ? route->frame.sequence : 0;
        }
    }

    // The expired owner's service, menu and camera flag must also pass CameraRetry.
    // The XR request may arrive before the consumer has replaced the stale view.
    LensCheck Check(const views::Route& first, const views::Route& latest, std::uint64_t verified,
                    const DualViewTrial& trial, std::uint64_t now) const {
        if (!id_ || waiting_ || now < at_ || now - at_ > core::kFirstCameraCheckMs || latest.seen_ms > now || latest.Left(first, true))
            return LensCheck::Lost;
        // At 25 fps the second stable advance can be at 120 ms. Allow only
        // that last confirmation, after a first advance with the profile back.
        const bool final = now - at_ > core::kLensCheckMs;
        const bool restored = trial.restored() && !trial.releasing() && latest.frame.viewport == first.frame.viewport;
        if (final && (!advancing_ || !restored || !latest.stable || latest.frame.sequence < advancing_)) return LensCheck::Lost;
        const auto state = CheckLens(first.frame, latest.frame, verified);
        if (state != LensCheck::Ready) return state;
        if (latest.seen_ms < at_) return LensCheck::Lost;
        if (trial.releasing() || latest.changing()) return LensCheck::Pending;
        if (!restored || (final && latest.frame.sequence == advancing_)) return LensCheck::Lost;
        return LensCheck::Ready;
    }

private:
    std::uint64_t id_ = 0, at_ = 0, advancing_ = 0, waiting_ = 0;
    std::optional<std::uint64_t> renewed_ms_;
};

}  // namespace ds2
