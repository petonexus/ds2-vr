// The leases of the game's first person, and the head that they carry.
#include <algorithm>
#include <string>

#include "core/body_request.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::TakeLeases(Step& s) {
    if (s.now >= retry_) {
        retry_ = s.now + kRetryMs;
        // The game accepts a head in third person and drops it a frame later, so first person has to be back before.
        bool ready = !head_.id.empty() || !first_person_;
        // The native page can take the stick before the asynchronous camera release completes.
        // The return to exploration restarts the first-person blend.
        if (!ready && s.now >= first_person_at_ && FirstPersonGoesOn() &&
            !s.controllers.input.left.menu && !(s.pad.keys.buttons & core::kPadStart) && !held_) {
            // On return from the map the renderer can still be interpolating
            // after the normal blend. An immediately invalidated lease then
            // looks like a second menu. Observe the camera before requesting
            // it again, for at most 150 ms, with no change to the menu hold.
            const auto elapsed = first_person_since_ && s.now >= first_person_since_ ? s.now - first_person_since_ : 0;
            if (elapsed >= kBlendMs && elapsed < kBlendMs + 150 &&
                ask_("head").find("\"lens_changing\": true") != std::string::npos) {
                retry_ = s.now + 50;
            } else if (!ask_("viewpoint on").starts_with("{\"ok\": true")) {
                first_person_since_ = 0;
            } else {
                if (!first_person_since_) first_person_since_ = s.now;
                ready = s.now - first_person_since_ >= kBlendMs;
                if (!ready) retry_ = first_person_since_ + kBlendMs;
            }
        }
        if (pad_.id.empty()) Take(pad_, s.now);
        for (Lease* lease : {&head_, &arms_}) if (ready && lease->id.empty()) Take(*lease, s.now);
    }
}

// The camera looks where the head will look when the picture is seen. The hands, the body and every gesture keep the head as it is.
core::HeadSample BodyFeed::CameraHead(const StereoFrame& frame, core::HeadSample head) const {
    if (!frame.ahead || !head.rotation) return head;
    auto center = head_center_;
    const auto ahead = SampleHeadFrame(center, frame, true, {ToCore((*frame.ahead)[0]), ToCore((*frame.ahead)[1])});
    if (ahead.rotation && center.centred() == head_center_.centred()) head.rotation = ahead.rotation;
    return head;
}

bool BodyFeed::SendHead(Step& s) {
    // A render-thread lens change may arrive before the new native camera has reached
    // the consumer. The old lease is dead. Only a newer view from that owner can offer a new one.
    const bool can_retake = first_person_ && focused_ && !held_ && s.head.rotation && s.head.position &&
                            FirstPersonGoesOn() && !s.controllers.input.left.menu &&
                            !(s.pad.keys.buttons & core::kPadStart);
    const auto owner = [](const std::string& text) {
        if (text.find("\"board_camera\": true") != std::string::npos) return LensOwner::Board;
        if (text.find("\"startup_camera\": true") != std::string::npos) return LensOwner::Startup;
        return LensOwner::Ordinary;
    };
    if (!checking_.empty()) {
        const auto window = checking_owner_ == LensOwner::Board ? kBlendMs :
                            checking_owner_ == LensOwner::Startup ? core::kFirstCameraCheckMs : core::kLensCheckMs;
        if (!can_retake || s.now < check_at_ || s.now - check_at_ > window || s.frame.view_epoch != check_epoch_ || !head_.id.empty()) {
            checking_.clear();
        } else if (s.now > check_at_) {
            const auto status = ask_("head");
            if (std::to_string(core::LeaseId(status)) != checking_ || owner(status) != checking_owner_) checking_.clear();
            else if (status.find("\"same_camera\": true") != std::string::npos) {
                if (checking_owner_ != LensOwner::Ordinary) {
                    // Check the old owner again on the same locked call that accepts the new lease.
                    // The board can change lens repeatedly. Startup was already rate-limited below.
                    if (checking_owner_ == LensOwner::Board && s.now < retake_at_) return false;
                    const auto reply = ask_("head retry " + checking_ + " " + std::to_string((std::min)(until_ - s.now, kLeaseMs)));
                    if (const auto id = core::LeaseId(reply)) head_.id = std::to_string(id);
                    retake_at_ = s.now + kRetryMs;
                    checking_.clear();
                    return false;
                }
                checking_.clear();
                Take(head_, s.now);
                return false;  // the first pose belongs to the next tracked frame
            } else if (status.find("\"camera_pending\": true") == std::string::npos) checking_.clear();
        }
    }
    if (head_.id.empty()) {
        crouched_.reset();
        return false;
    }
    // The release can finish between two sends. Consume the return on the first real sample even if it succeeds.
    const bool returning = returning_at_ && s.now >= returning_at_ && s.now - returning_at_ <= 100 &&
                           first_person_ && focused_ && !held_ && s.head.rotation && !s.controllers.input.left.menu &&
                           !(s.pad.keys.buttons & core::kPadStart);
    returning_at_ = 0;
    const auto reply = ask_(core::HeadRequest(head_.id, CameraHead(s.frame, s.head)));
    if (reply.find("\"expired\": true") != std::string::npos) {
        const auto previous = owner(reply);
        const bool board = previous == LensOwner::Board;
        if (!returning && can_retake && (board || s.now >= retake_at_) &&
            (reply.find("\"camera_pending\": true") != std::string::npos ||
             (previous != LensOwner::Ordinary && reply.find("\"same_camera\": true") != std::string::npos))) {
            checking_ = head_.id;
            checking_owner_ = previous;
            check_at_ = s.now;
            check_epoch_ = s.frame.view_epoch;
            if (!board) retake_at_ = s.now + kRetryMs;
        }
        head_.id.clear();
    }
    const bool taken = reply.starts_with("{\"ok\": true");
    if (taken && s.head.position && focused_ && !held_ && menu_ == core::MenuStick::Analog && !s.controllers.input.left.menu) {
        unstable_ = s.duplicate ? s.previous_warning : core::BalanceWarning(s.arms);
        if (!s.duplicate && !on_ladder_ && !on_rope_ && !on_zipline_) FeelWalking(s.arms, s.pedal_tracked, s.now);
    } else ClearWalkingHands();
    crouched_ = core::Crouched(reply);
    if (head_.id.empty()) {
        PauseCargo();
        first_person_at_ = s.now + kMenuMs;
        first_person_since_ = 0;
        if (returning) {
            first_person_at_ = retry_ = s.now;  // ask again next frame, preserving the normal first-person blend
            return false;
        }
        // A changed lens with the same first-person camera can take a new head without a viewpoint request.
        // If the retry fails, leave the full menu interval in place.
        if (can_retake && checking_.empty() && s.now >= retake_at_ && reply.find("\"same_camera\": true") != std::string::npos) {
            retake_at_ = s.now + kRetryMs;
            Take(head_, s.now);
        }
    }
    return taken && s.head.rotation.has_value();
}

}  // namespace xr
