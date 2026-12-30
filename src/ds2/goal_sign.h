// Where the current step of the watch is, from the game's own list of mission marks, for the arrow beside its words.
#pragma once

#include <cstdint>
#include <future>
#include <optional>
#include <string>

#include "core/goal_arrow.h"
#include "core/pose.h"
#include "decima/mission_marker.h"

namespace xr { class BodyFeed; }

namespace ds2 {

// The producer can turn the camera between placing the compass and drawing its arrow.
// Keep the view and tracking transform that gave this particular bearing.
struct RideView {
    unsigned heading;
    decima::ViewFrustum camera;
    core::Pose tracking;
};

class GoalSign {
public:
    std::uint64_t mission = 0;  // the key of the mission whose step the watch shows, from the same look at the game; zero for none
    // `screen` is where the watch's screen stands and `head` where the head is, both in the room. Nothing without a mark, or while the
    // game's list and the watch do not agree.
    core::GoalArrow Follow(const core::Pose& screen, const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now,
                           const RideView* ride = nullptr);

    // Read against a pointing controller. No update to the wrist report and no stale camera fallback.
    core::GoalArrow Point(const core::Pose& hand, const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now) {
        arrow_ = Look(hand, head, body, now, nullptr);
        return drawn_at_ == now && agreed_ == read_at_ ? arrow_ : core::GoalArrow{};
    }

private:
    core::GoalArrow Look(const core::Pose& screen, const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now,
                         const RideView* ride);

    std::optional<decima::MissionMark> mark_;
    std::uint64_t of_ = 0, read_at_ = 0, agreed_ = 0, drawn_at_ = 0;
    core::GoalArrow arrow_;
};

// The driver's compass stays below the gaze. The destination remains in the world.
std::optional<RideView> RideHeading(const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now);

class RideCompass {
public:
    void Point(const std::optional<RideView>& view);
    std::optional<unsigned> heading() const { return view_ ? std::optional(view_->heading) : std::nullopt; }
    core::GoalArrow Arrow(const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now, bool goal);
    void Drawn() { drawn_ = true; }  // the overlay made the layer list
    // After xrEndFrame. False when the native compass should take over.
    bool Submitted(std::uint64_t now, bool stereo);

private:
    std::optional<RideView> view_;
    void Forget();
    const void* rider_ = nullptr;
    GoalSign sign_;
    core::GoalArrow pending_;
    std::uint64_t sent_at_ = 0;
    bool drawn_ = false;
    std::future<std::uint64_t> request_;
    std::uint64_t asked_at_ = 0, read_at_ = 0;
    bool retried_ = false;
};

std::string GoalArrowJson(std::uint64_t now);  // what the watch shows of it, for `vr status`

}  // namespace ds2
