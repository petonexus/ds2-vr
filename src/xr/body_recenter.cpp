#include "xr/body_feed.h"

#include <cmath>
#include <utility>

namespace xr {
namespace {

bool TrackedGrip(const HandPose& hand) {
    const auto q = hand.pose.orientation;
    const float norm = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
    return hand.valid && hand.tracked && norm >= .99f && norm <= 1.01f && std::isfinite(core::Length(hand.pose.position));
}

}  // namespace

std::optional<core::RecenterResult> BodyFeed::Calibrate(const StereoFrame& frame, const ControllerFrame& controllers,
                                                        core::CalibrationPosture posture,
                                                        std::optional<core::RecenterRequest> request) {
    using core::CalibrationPosture;
    const bool new_request = request && request->id > recenter_seen_;
    if (new_request) recenter_seen_ = request->id;
    // An old capture must not outlive the click or panel opening that owns it.
    if (!request || (pending_calibration_ && pending_calibration_->id != request->id)) pending_calibration_.reset();
    const auto decline = [&]() -> std::optional<core::RecenterResult> {
        if (new_request) return core::RecenterResult{request->id, false};
        if (const auto canceled = std::exchange(pending_calibration_, {}))
            return core::RecenterResult{canceled->id, false};
        return std::nullopt;
    };

    const auto now = frame.view_tick;
    const auto origin = frame.ReferenceEpoch();
    // The game tick bounds age and detects clock reversal, but two distinct XR samples can share it.
    skip_calibration_frame_ = !frame.view_serial || frame.view_serial <= calibration_serial_ ||
                              frame.view_epoch < calibration_epoch_ || origin < calibration_origin_ || now < calibration_tick_;
    const bool eligible = (InWorld() || InRoom()) && controllers.focused && Tracked(frame, true);
    const bool tracked_hands = eligible && TrackedGrip(controllers.pose.left.grip) && TrackedGrip(controllers.pose.right.grip);
    const bool expired = pending_calibration_ && now >= pending_calibration_->captured_at &&
                         now - pending_calibration_->captured_at >= core::PadLease::sample_lifetime;
    if (skip_calibration_frame_) {
        if (!tracked_hands) calibration_hands_ = false;
        if (new_request || !tracked_hands || expired || now < calibration_tick_ || frame.view_epoch > calibration_epoch_ ||
            origin > calibration_origin_ || (request && request->posture != posture)) return decline();
        return std::nullopt;
    }

    const bool interrupted = frame.view_epoch != calibration_epoch_ || now - calibration_tick_ >= core::kHeadsetAwayMs;
    const bool space_changed = origin != calibration_origin_;
    if (space_changed) {
        posture_references_ = {};
        room_reference_.reset();
        active_reference_ = CalibrationPosture::Unknown;
    }
    if (interrupted || space_changed) {
        board_lean_.Interrupt();
        prior_posture_ = CalibrationPosture::Unknown;
        calibration_hands_ = false;
        // Focus and frame loss invalidate action continuity, even if the coordinates did not change.
        grip_center_.InterruptTracking();
        stance_.InterruptTurn();
        InterruptGun();
    }
    calibration_epoch_ = frame.view_epoch;
    calibration_origin_ = origin;
    calibration_serial_ = frame.view_serial;
    calibration_tick_ = now;

    // On a menu or a loading screen no body stands whose posture could count. There the head alone is the centre, at once, and the
    // world that comes finds it so.
    if (new_request && !InWorld() && controllers.focused && Tracked(frame, true)) {
        if (const auto seen = core::TrackedHeadReference(ToEyes(frame.views))) {
            posture_references_ = {};
            room_reference_ = *seen;
            active_reference_ = prior_posture_ = CalibrationPosture::Unknown;
            head_center_.SetReference(*seen, now, origin);
            grip_center_.SetReference(*seen, now, origin);
            ++calibration_revision_;
            ++centred_off_world_;
            return core::RecenterResult{request->id, true};
        }
    }

    const auto reference = eligible ? core::TrackedHeadReference(ToEyes(frame.views)) : std::nullopt;
    const auto previous = std::exchange(prior_posture_, reference ? posture : CalibrationPosture::Unknown);
    const bool hands = reference && tracked_hands;
    const bool hands_settled = std::exchange(calibration_hands_, hands) && hands;
    if (!reference || posture == CalibrationPosture::Unknown || previous != posture) return decline();

    std::optional<core::RecenterResult> result;
    if (new_request) {
        if (request->posture != posture || !hands_settled) return decline();
        pending_calibration_ = PendingCalibration{*reference, now, request->id};
    } else if (pending_calibration_ && (!hands || expired)) {
        result = decline();
    }
    // The head lease can accept the later XR serial at the same tick. The arm lease cannot.
    // Keep both on their previous basis until the arm stream can receive the new one.
    if (now <= last_) return result;

    if (!room_reference_) room_reference_ = head_center_.reference().value_or(*reference);
    auto& saved = posture_references_[static_cast<std::size_t>(posture)];
    const auto captured = std::exchange(pending_calibration_, {});
    if (captured) {
        saved = captured->reference;
        board_lean_ = {};
    }
    // Restoring a saved basis does not need the missing hand. On reacquisition it uses the same basis as the head.
    if (captured || active_reference_ != posture) {
        const auto& next = saved ? *saved : *room_reference_;
        const auto& current = head_center_.reference();
        if (!current || core::Length(current->position - next.position) > 1.e-5f ||
            core::Length(core::HeadForward(current->orientation) - core::HeadForward(next.orientation)) > 1.e-5f) {
            head_center_.SetReference(next, now, origin);
            grip_center_.SetReference(next, now, origin);
            PauseCargo();
            ++calibration_revision_;
        } else if (saved) {
            // An identical manual choice is still a calibration, but does not interrupt either input stream.
            head_center_.KeepReference();
            grip_center_.KeepReference();
        }
        active_reference_ = posture;
    }
    if (captured) return core::RecenterResult{captured->id, true};
    return result;
}

void BodyFeed::ResetCalibration() {
    posture_references_ = {};
    room_reference_.reset();
    prior_posture_ = active_reference_ = core::CalibrationPosture::Unknown;
    pending_calibration_.reset();
    calibration_epoch_ = calibration_origin_ = calibration_serial_ = calibration_tick_ = 0;
    calibration_hands_ = skip_calibration_frame_ = false;
}

}  // namespace xr
