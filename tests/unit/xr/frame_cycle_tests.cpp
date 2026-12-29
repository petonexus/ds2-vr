#include "xr/frame_cycle.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

XrFrameState Frame(XrTime time, XrBool32 should_render) {
    XrFrameState frame{XR_TYPE_FRAME_STATE};
    frame.predictedDisplayTime = time;
    frame.predictedDisplayPeriod = 11'111'111;
    frame.shouldRender = should_render;
    return frame;
}

constexpr XrViewStateFlags ValidViews =
    XR_VIEW_STATE_ORIENTATION_VALID_BIT |
    XR_VIEW_STATE_POSITION_VALID_BIT;

// One whole frame that draws a new image: wait, begin, acquire, wait for it, locate, render, release, end.
xr::FrameCyclePolicy DrawnFrame(xr::FrameCyclePolicy policy, XrTime time) {
    using namespace xr;
    policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(time, XR_TRUE), 3).policy;
    policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
    policy = ObserveAcquireImage(policy, XR_SUCCESS, 1).policy;
    policy = ObserveWaitImage(policy, XR_SUCCESS).policy;
    policy = ObserveLocateViews(policy, XR_SUCCESS, ValidViews, 2).policy;
    policy = CompleteStereoRender(policy, true).policy;
    policy = ObserveReleaseImage(policy, XR_SUCCESS).policy;
    return ObserveEndFrame(policy, XR_SUCCESS).policy;
}

// With no new pair from the game, a frame shows the image released last: the headset learns the view, but no image is
// taken, drawn or given back, so frame generation counts no new frame of the game's.
void Reuse() {
    using namespace xr;
    FrameCyclePolicy policy{};
    policy.reuse_image = true;
    policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) == FrameAction::AcquireImage, "with no image given back yet, one is drawn all the same");
    policy = DrawnFrame({}, 100);
    policy.reuse_image = true;
    policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(200, XR_TRUE), 3).policy;
    policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) == FrameAction::LocateViews, "the image released last is shown again: none is taken");
    policy = ObserveLocateViews(policy, XR_SUCCESS, ValidViews, 2).policy;
    Require(NextFrameAction(policy) == FrameAction::RenderStereo, "the views are still located, for the game's head");
    policy = CompleteStereoRender(policy, true).policy;
    Require(NextFrameAction(policy) == FrameAction::EndFrameWithProjection, "and none is given back: the frame ends");
    policy = ObserveEndFrame(policy, XR_SUCCESS).policy;
    Require(policy.completed_frame_count == 2 && policy.has_released_image && !policy.reuse_image,
            "the next frame draws unless asked again, and the image stays there to show");
    policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(300, XR_FALSE), 0).policy;
    policy.reuse_image = true;
    policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) == FrameAction::EndFrameWithoutLayers, "a frame the runtime does not want shows nothing");
}

// A frame that shows the last image again took no image, so a lost track or a failed locate ends it with nothing to give
// back. Giving one back would be out of order, and the runtime would end the session.
void ReuseWithoutTracking() {
    using namespace xr;
    for (const bool failed : {true, false}) {
        FrameCyclePolicy policy = DrawnFrame({}, 100);
        policy.reuse_image = true;
        policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(200, XR_TRUE), 3).policy;
        policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
        policy = ObserveLocateViews(policy, failed ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS,
                                    failed ? ValidViews : XR_VIEW_STATE_ORIENTATION_VALID_BIT, 2).policy;
        Require(NextFrameAction(policy) == FrameAction::EndFrameWithoutLayers,
                "a repeated frame without views ends without giving back an image it never took");
        policy = ObserveEndFrame(policy, XR_SUCCESS).policy;
        Require(policy.phase != FramePhase::Terminal && policy.has_released_image, "and the session goes on");
    }
}

// An image taken but not drawn is given back empty: it must not be shown again.
void UndrawnImageIsNotShownAgain() {
    using namespace xr;
    FrameCyclePolicy policy = DrawnFrame({}, 100);
    policy = ObserveWaitFrame(policy, XR_SUCCESS, Frame(200, XR_TRUE), 3).policy;
    policy = ObserveBeginFrame(policy, XR_SUCCESS).policy;
    policy = ObserveAcquireImage(policy, XR_SUCCESS, 1).policy;
    policy = ObserveWaitImage(policy, XR_SUCCESS).policy;
    policy = ObserveLocateViews(policy, XR_SUCCESS, ValidViews, 2).policy;
    policy = CompleteStereoRender(policy, false).policy;
    policy = ObserveReleaseImage(policy, XR_SUCCESS).policy;
    policy = ObserveEndFrame(policy, XR_SUCCESS).policy;
    Require(!policy.has_released_image, "an image given back without a picture is not one to show again");
}

} // namespace

int main() {
    using namespace xr;

    FrameCyclePolicy policy{};
    Require(NextFrameAction(policy) == FrameAction::WaitFrame,
            "a cycle starts by waiting exactly once");
    auto decision = ObserveWaitFrame(
        policy, XR_SUCCESS, Frame(1'000'000'000, XR_TRUE), 3);
    Require(decision.status == FramePolicyStatus::Complete &&
                NextFrameAction(decision.policy) ==
                    FrameAction::BeginFrame,
            "successful wait advances to begin");
    policy = ObserveBeginFrame(
        decision.policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::AcquireImage,
            "renderable frames acquire only after begin");
    policy = ObserveAcquireImage(policy, XR_SUCCESS, 2).policy;
    Require(NextFrameAction(policy) == FrameAction::WaitImage,
            "acquired images must be waited");
    const auto timeout = ObserveWaitImage(policy, XR_TIMEOUT_EXPIRED);
    Require(timeout.status == FramePolicyStatus::RetryImageWait &&
                timeout.policy.phase == policy.phase &&
                timeout.policy.display_time == policy.display_time &&
                timeout.policy.image_index == policy.image_index &&
                NextFrameAction(timeout.policy) ==
                    FrameAction::WaitImage,
            "image timeout preserves the exact lease for a retry");
    policy = ObserveWaitImage(timeout.policy, XR_SUCCESS).policy;
    policy = ObserveLocateViews(
        policy, XR_SUCCESS, ValidViews, 2).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::RenderStereo,
            "two valid views are required before rendering");
    policy = CompleteStereoRender(policy, true).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::ReleaseImage,
            "render completion never bypasses release");
    policy = ObserveReleaseImage(policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::EndFrameWithProjection,
            "successful rendering submits one projection layer");
    policy = ObserveEndFrame(policy, XR_SUCCESS).policy;
    Require(policy.phase == FramePhase::ReadyToWait &&
                policy.has_completed_frame &&
                policy.last_display_time == 1'000'000'000 &&
                policy.completed_frame_count == 1,
            "end completes the frame and preserves its display time");

    decision = ObserveWaitFrame(
        policy, XR_SUCCESS, Frame(1'011'111'111, XR_FALSE), 0);
    policy = ObserveBeginFrame(decision.policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::EndFrameWithoutLayers,
            "shouldRender false skips every image and rendering action");
    policy = ObserveEndFrame(policy, XR_SUCCESS).policy;
    Require(policy.completed_frame_count == 2,
            "zero-layer frames still preserve runtime synchronization");

    const auto stale = ObserveWaitFrame(
        policy, XR_SUCCESS, Frame(1'011'111'111, XR_TRUE), 3);
    Require(stale.status ==
                FramePolicyStatus::NonMonotonicDisplayTime &&
                stale.policy.phase == FramePhase::Terminal,
            "predicted display time must increase between frames");

    FrameCyclePolicy acquire_failure{};
    acquire_failure = ObserveWaitFrame(
        acquire_failure, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    acquire_failure = ObserveBeginFrame(
        acquire_failure, XR_SUCCESS).policy;
    const auto acquire_failed = ObserveAcquireImage(
        acquire_failure, XR_ERROR_RUNTIME_FAILURE, 0);
    Require(acquire_failed.status == FramePolicyStatus::ApiFailure &&
                NextFrameAction(acquire_failed.policy) ==
                    FrameAction::EndFrameWithoutLayers,
            "acquire failure ends the begun frame without a false lease");

    FrameCyclePolicy locate_failure{};
    locate_failure = ObserveWaitFrame(
        locate_failure, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    locate_failure = ObserveBeginFrame(
        locate_failure, XR_SUCCESS).policy;
    locate_failure = ObserveAcquireImage(
        locate_failure, XR_SUCCESS, 0).policy;
    locate_failure = ObserveWaitImage(
        locate_failure, XR_SUCCESS).policy;
    const auto invalid_views = ObserveLocateViews(
        locate_failure,
        XR_SUCCESS,
        XR_VIEW_STATE_ORIENTATION_VALID_BIT,
        2);
    Require(invalid_views.status ==
                FramePolicyStatus::InvalidViewState &&
                NextFrameAction(invalid_views.policy) ==
                    FrameAction::ReleaseImage &&
                !invalid_views.policy.submit_projection,
            "invalid view pose releases the waited image before zero-layer end");
    policy = ObserveReleaseImage(
        invalid_views.policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::EndFrameWithoutLayers,
            "invalid view data can never reach projection submission");

    FrameCyclePolicy render_failure{};
    render_failure = ObserveWaitFrame(
        render_failure, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    render_failure = ObserveBeginFrame(
        render_failure, XR_SUCCESS).policy;
    render_failure = ObserveAcquireImage(
        render_failure, XR_SUCCESS, 0).policy;
    render_failure = ObserveWaitImage(
        render_failure, XR_SUCCESS).policy;
    render_failure = ObserveLocateViews(
        render_failure, XR_SUCCESS, ValidViews, 2).policy;
    const auto render_failed =
        CompleteStereoRender(render_failure, false);
    Require(render_failed.status == FramePolicyStatus::RenderFailed &&
                NextFrameAction(render_failed.policy) ==
                    FrameAction::ReleaseImage,
            "render failure preserves mandatory image release");
    policy = ObserveReleaseImage(
        render_failed.policy, XR_SUCCESS).policy;
    Require(NextFrameAction(policy) ==
                FrameAction::EndFrameWithoutLayers,
            "failed rendering cannot submit stale projection content");

    FrameCyclePolicy invalid_index{};
    invalid_index = ObserveWaitFrame(
        invalid_index, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    invalid_index = ObserveBeginFrame(
        invalid_index, XR_SUCCESS).policy;
    const auto bad_index = ObserveAcquireImage(
        invalid_index, XR_SUCCESS, 3);
    Require(bad_index.status == FramePolicyStatus::InvalidImageIndex &&
                bad_index.policy.phase == FramePhase::Terminal,
            "out-of-range runtime image indices fail closed");

    FrameCyclePolicy discarded{};
    discarded = ObserveWaitFrame(
        discarded, XR_SUCCESS, Frame(100, XR_FALSE), 0).policy;
    const auto frame_discarded = ObserveBeginFrame(
        discarded, XR_FRAME_DISCARDED);
    Require(frame_discarded.status ==
                FramePolicyStatus::FrameDiscarded &&
                NextFrameAction(frame_discarded.policy) ==
                    FrameAction::EndFrameWithoutLayers,
            "discarded prior frame still begins the current frame");

    const auto invalid_structure = ObserveWaitFrame(
        FrameCyclePolicy{}, XR_SUCCESS, XrFrameState{}, 3);
    Require(invalid_structure.status ==
                FramePolicyStatus::InvalidFrameState &&
                invalid_structure.policy.phase == FramePhase::Terminal,
            "invalid frame-state structure fails closed");
    XrFrameState invalid_period = Frame(100, XR_TRUE);
    invalid_period.predictedDisplayPeriod = 0;
    Require(ObserveWaitFrame(
                FrameCyclePolicy{}, XR_SUCCESS, invalid_period, 3)
                .status == FramePolicyStatus::InvalidFrameState,
            "non-positive display periods are rejected");
    XrFrameState invalid_boolean = Frame(100, XR_TRUE);
    invalid_boolean.shouldRender = 2;
    Require(ObserveWaitFrame(
                FrameCyclePolicy{}, XR_SUCCESS, invalid_boolean, 3)
                .status == FramePolicyStatus::InvalidFrameState,
            "non-OpenXR shouldRender values are rejected");
    Require(ObserveWaitFrame(
                FrameCyclePolicy{}, XR_SUCCESS,
                Frame(100, XR_TRUE), 0)
                .status == FramePolicyStatus::InvalidImageCount &&
                ObserveWaitFrame(
                    FrameCyclePolicy{}, XR_SUCCESS,
                    Frame(100, XR_TRUE), MaximumFramePolicyImages + 1)
                .status == FramePolicyStatus::InvalidImageCount,
            "renderable frames require a bounded non-empty image set");

    FrameCyclePolicy locate_api_failure{};
    locate_api_failure = ObserveWaitFrame(
        locate_api_failure, XR_SUCCESS, Frame(100, XR_TRUE), 3).policy;
    locate_api_failure = ObserveBeginFrame(
        locate_api_failure, XR_SUCCESS).policy;
    locate_api_failure = ObserveAcquireImage(
        locate_api_failure, XR_SUCCESS, 0).policy;
    locate_api_failure = ObserveWaitImage(
        locate_api_failure, XR_SUCCESS).policy;
    const auto locate_failed = ObserveLocateViews(
        locate_api_failure, XR_ERROR_RUNTIME_FAILURE, 0, 0);
    Require(locate_failed.status == FramePolicyStatus::ApiFailure &&
                NextFrameAction(locate_failed.policy) ==
                    FrameAction::ReleaseImage,
            "locate failure still releases a successfully waited image");

    FrameCyclePolicy release_failure = locate_failed.policy;
    const auto release_failed = ObserveReleaseImage(
        release_failure, XR_ERROR_RUNTIME_FAILURE);
    Require(release_failed.status == FramePolicyStatus::ApiFailure &&
                release_failed.policy.phase == FramePhase::Terminal,
            "release failure terminates instead of submitting an image still owned");

    FrameCyclePolicy end_failure{};
    end_failure = ObserveWaitFrame(
        end_failure, XR_SUCCESS, Frame(100, XR_FALSE), 0).policy;
    end_failure = ObserveBeginFrame(end_failure, XR_SUCCESS).policy;
    const auto end_failed = ObserveEndFrame(
        end_failure, XR_ERROR_RUNTIME_FAILURE);
    Require(end_failed.status == FramePolicyStatus::ApiFailure &&
                end_failed.policy.phase == FramePhase::Terminal,
            "end failure terminates instead of retrying an ambiguous frame");

    const auto loss = ObserveWaitFrame(
        FrameCyclePolicy{}, XR_SESSION_LOSS_PENDING,
        Frame(100, XR_TRUE), 3);
    Require(loss.status == FramePolicyStatus::SessionLossPending &&
                NextFrameAction(loss.policy) ==
                    FrameAction::Terminate,
            "qualified session loss terminates before frame work");

    const auto out_of_order = ObserveEndFrame(
        FrameCyclePolicy{}, XR_SUCCESS);
    Require(out_of_order.status ==
                FramePolicyStatus::ActionOutOfOrder &&
                out_of_order.policy.phase == FramePhase::ReadyToWait,
            "out-of-order calls do not mutate the policy");

    Require(std::string(FramePolicyStatusName(
                FramePolicyStatus::RetryImageWait)) ==
                "retry_image_wait" &&
                std::string(FrameActionName(
                    FrameAction::EndFrameWithoutLayers)) ==
                "end_frame_without_layers",
            "frame policy telemetry names remain stable");

    Reuse();
    ReuseWithoutTracking();
    UndrawnImageIsNotShownAgain();
    std::cout << "[PASS] OpenXR frame-cycle policy preserves call, lease, and zero-layer order.\n";
    return 0;
}
