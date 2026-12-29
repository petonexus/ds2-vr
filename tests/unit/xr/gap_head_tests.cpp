#include "xr/gap_head.h"
#include "xr/body_feed.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", why);
    std::exit(1);
}

XrResult result = XR_SUCCESS;
std::uint32_t count = 2;
constexpr auto tracked = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                         XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
XrViewStateFlags flags = tracked;
int calls = 0;

XrResult XRAPI_CALL Convert(XrInstance, const LARGE_INTEGER* qpc, XrTime* time) {
    Check(qpc->QuadPart > 0, "uses the performance counter");
    *time = 99;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL Locate(XrSession, const XrViewLocateInfo* info, XrViewState* state, std::uint32_t capacity,
                           std::uint32_t* n, XrView* views) {
    ++calls;
    Check(info->displayTime == 99 && info->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO &&
          capacity == 2 && views[1].type == XR_TYPE_VIEW, "uses current time for two initialized views");
    *n = count;
    state->viewStateFlags = flags;
    for (int i = 0; i < 2; ++i) views[i].pose = {{0, 0, 0, 1}, {i ? .03f : -.03f, 1.7f, 0}};
    return result;
}

}  // namespace

int main() {
    xr::GapHead gap;
    Check(!gap.Due(70), "starts disarmed");
    gap.Arm(100);
    Check(!gap.Due(150) && gap.Due(165) && !gap.Due(166) && gap.Due(230), "bounded samples only in long gaps");
    Check(!gap.Due(1100), "a stalled game cannot hold the camera indefinitely");
    xr::HeadQuery query{nullptr, Locate, XR_NULL_HANDLE, XR_NULL_HANDLE, XR_NULL_HANDLE};
    std::uint64_t serial = 2;
    Check(!query.Read(90, 0, serial), "the time extension is optional");
    query.convert = Convert;
    Check(!query.Read(99, 0, serial) && !calls, "never go back behind the last predicted display time");
    result = XR_SESSION_LOSS_PENDING;
    Check(!query.Read(90, 0, serial), "a lost session supplies no pose");
    result = XR_SUCCESS;
    count = 1;
    Check(!query.Read(90, 0, serial), "no mono pose");
    count = 2;
    flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    Check(!query.Read(90, 0, serial) && serial == 2, "no fabricated serial on tracking loss");
    flags = tracked;
    auto frame = query.Read(90, 5, serial);
    Check(frame && !frame->image && frame->view_epoch == 5 && frame->view_serial == 3 && serial == 3 &&
          frame->display_time == 99 && frame->view_tick, "a new tracked pose, without an image");
    std::vector<std::string> sent;
    xr::BodyFeed feed([&](const std::string& request) -> std::string {
        sent.push_back(request);
        return R"({"ok": true, "id": 6})";
    });
    std::string why;
    xr::ControllerFrame pad;
    pad.focused = true;
    frame->view_tick = 100;
    Check(!feed.RefreshHead(*frame) && feed.Begin(100, 1000, why) && feed.Send(*frame, pad), "only a real frame takes a head");
    sent.clear();
    frame->view_tick = 180;
    frame->view_serial = 4;
    for (auto& eye : frame->views) eye.pose.position.x += .125f;
    Check(feed.RefreshHead(*frame) && sent.size() == 1 && sent[0].starts_with("head sample 6 180 4 ") &&
          sent[0].find("0.125") != std::string::npos, "send a fresh head only, no inputs and no repeated hands");
    ++frame->view_epoch;
    Check(!feed.RefreshHead(*frame), "never recenter on an intervening sample");
    --frame->view_epoch;
    feed.Hold(true);
    Check(!feed.RefreshHead(*frame), "honour the panel");
    feed.Hold(false);
    frame->view_tick = 1100;
    Check(!feed.RefreshHead(*frame) && sent.size() == 1, "never renew expired control");
}
