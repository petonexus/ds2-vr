#include "ds2/goal_sign.h"

#include <atomic>
#include <chrono>
#include <utility>

#include "core/head_anchor.h"
#include "core/json.h"
#include "ds2/steering.h"
#include "ds2/view_probe.h"
#include "xr/body_feed.h"

namespace ds2 {
namespace {

struct OnWatch {
    core::GoalArrow arrow;
    std::uint64_t at = 0;
};
std::atomic<OnWatch> g_on_watch{OnWatch{}};

}  // namespace

// Measure the gaze in the same world axes as the watch's arrow. X is east and Y north.
std::optional<RideView> RideHeading(const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now) {
    const auto camera = NeutralCamera(now);
    const auto tracking = body.GripsToTracking(head);
    if (!camera || !tracking) return {};
    const auto relative = core::Multiply(core::Conjugate(tracking->orientation), head.orientation);
    const auto heading = decima::CompassHeading(*camera, core::Rotate(relative, {0, 0, -1}));
    if (!heading) return {};
    return RideView{*heading, *camera, *tracking};
}

void RideCompass::Forget() {
    rider_ = nullptr;
    sign_ = {};
    pending_ = {};
    sent_at_ = 0;
    asked_at_ = read_at_ = 0;  // an outstanding answer belongs to the previous hold
    retried_ = false;
}

void RideCompass::Point(const std::optional<RideView>& view) {
    drawn_ = false;
    if (view_.has_value() != view.has_value()) {
        Forget();
        g_on_watch.store({});
    }
    view_ = view;
}

core::GoalArrow RideCompass::Arrow(const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now, bool goal) {
    if (!view_) return {};
    // The watch is unavailable on a ride. Never wait on the headset thread for the list of orders.
    const auto* rider = goal ? PlayerEntity() : nullptr;
    if (rider_ != rider) {
        Forget();
        rider_ = rider;
    }
    const auto fresh = [now](std::uint64_t at) { return at && now >= at && now - at < 1000; };
    if (request_.valid() && request_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto found = request_.get();
            if (fresh(asked_at_)) {
                read_at_ = asked_at_;
                sign_.mission = found;
            }
        } catch (const std::exception&) {
            sign_.mission = 0;
        }
    }
    // A request still to finish cannot extend the previous destination's lifetime.
    if (!fresh(read_at_)) sign_.mission = 0;
    // The list can change between its two reads. Retry an empty result once before the next regular refresh.
    const auto gap = !sign_.mission && !retried_ ? 125u : 500u;
    if (rider && !request_.valid() && (!fresh(asked_at_) || now - asked_at_ >= gap)) {
        retried_ = !sign_.mission && asked_at_ != 0;
        asked_at_ = now;
        try {
            request_ = std::async(std::launch::async, []() -> std::uint64_t {
                static const auto tables = decima::ResolveMissionOrderTables();
                return tables ? decima::CurrentMission(*tables) : 0;
            });
        } catch (const std::exception&) {
            sign_.mission = 0;  // even without a worker he still has a bearing
        }
    }
    // The panel tilts down. Only the head's bearing should affect the arrow.
    pending_ = sign_.Follow(head, head, body, now, &*view_);
    return pending_;
}

bool RideCompass::Submitted(std::uint64_t now, bool stereo) {
    if (!view_) return false;
    const bool sent = std::exchange(drawn_, false) && stereo;
    g_on_watch.store(sent ? OnWatch{pending_, now} : OnWatch{});
    if (sent) sent_at_ = now;
    // One missed draw should not open and close the game's dial. A lost swapchain
    // rests for a full second. Return the dial much sooner, immediately on first use.
    return sent || (sent_at_ && now >= sent_at_ && now - sent_at_ < 100);
}

std::string GoalArrowJson(std::uint64_t now) {
    const auto [arrow, at] = g_on_watch.load();
    const bool shown = arrow.shown && (now < at || now - at < 500);
    return core::Json().Add("shown", shown).Add("here", shown && arrow.here)
        .Raw("step", shown && arrow.step ? std::to_string(*arrow.step) : "null").Add("metres", shown ? arrow.metres : 0u).Text();
}

core::GoalArrow GoalSign::Follow(const core::Pose& screen, const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now,
                                 const RideView* ride) {
    arrow_ = Look(screen, head, body, now, ride);
    if (!ride) g_on_watch.store({arrow_, now});
    return arrow_;
}

core::GoalArrow GoalSign::Look(const core::Pose& screen, const core::Pose& head, const xr::BodyFeed& body, std::uint64_t now,
                               const RideView* ride) {
    constexpr std::uint64_t kReadMs = 250, kAgreesMs = 1000, kFrameMs = 500;
    if (mission != of_) {
        of_ = mission;
        mark_.reset();
        read_at_ = 0;
        arrow_ = {};
    }
    if (!mission) return {};
    static const auto tables = decima::ResolveMarkTables();
    const auto me = tables ? PlayerBody() : std::nullopt;
    if (me && (!read_at_ || now < read_at_ || now - read_at_ >= kReadMs)) {
        read_at_ = now;
        const auto marks = decima::ReadMissionMarks(*tables, mission);
        // The game writes the list anew all the time. A place that it named a moment ago holds while two looks do not agree.
        if (marks.state == decima::MarkState::Ready) mark_ = decima::FirstTaskMark(marks, me->position), agreed_ = now;
        else if (marks.state != decima::MarkState::Changed || now - agreed_ > kAgreesMs) mark_.reset();
    }
    if (!me || !mark_) return {};
    const auto camera = ride ? std::optional(ride->camera) : NeutralCamera(now);
    const auto to = ride ? std::optional(ride->tracking) : body.GripsToTracking(head);
    if (!camera || !to) {  // one slow frame of the game is no lost goal
        return now - drawn_at_ < kFrameMs ? arrow_ : core::GoalArrow{};
    }
    const auto at = core::TransformPose(*to, {{}, decima::FromCamera(*camera, mark_->place)}).position;
    drawn_at_ = now;
    return core::ArrowTo(screen, at - head.position, decima::MetresTo(*mark_, me->position), mark_->radius, arrow_);
}

}  // namespace ds2
