// A brief loss of tracking interrupts the action stream. Only a new reference space moves the origin.
#include "xr/tracked_body.h"
#include "studio.h"

using namespace sim;

namespace {

bool Centered(const core::HeadSample& sample) {
    return sample.rotation && sample.position && Near(core::Length(*sample.position), 0) &&
           Near(core::Length({sample.rotation->x, sample.rotation->y, sample.rotation->z}), 0);
}

}  // namespace

int main() {
    Studio studio("ds2vr head tracking");
    Player& player = studio.player();
    player.Command("ipd 64\nhead pose 0 1.7 0 0 0 0\nhand l grip pose -.25 1.25 -.4 0 0 0");
    core::HeadCenter center;
    core::GripCenter grips;
    core::GripSample hands{};
    core::HeadSample latest{};
    std::uint64_t epoch = 0, origin = 0, samples = 0;
    studio.camera = [&](const xr::StereoFrame& frame, const xr::ControllerFrame& controllers, std::vector<lab::Box>&) {
        const auto eyes = xr::ToEyes(frame.views);
        latest = xr::SampleHeadFrame(center, frame, controllers.focused, eyes);
        hands = xr::SampleGripFrame(grips, frame, controllers, eyes);
        origin = frame.ReferenceEpoch();
        epoch = frame.view_epoch;
        ++samples;
        return eyes;
    };

    player.ShowUntil("no focused head sample", [&] { return latest.rotation.has_value(); });
    Check(Centered(latest), "the stationary tracked head establishes a neutral pose");
    player.Command("head pose 0.025 1.715 -0.03 0 8 0");
    Check(latest.rotation && latest.position && Near(latest.position->x, 0.025f) &&
              Near(latest.position->y, 0.015f) && Near(latest.position->z, -0.03f) &&
              !Near(latest.rotation->x, 0),
          "xr-sim supplies position and pitch in the same head sample");

    const auto before_loss = epoch;
    const auto initial_origin = origin;
    player.Command("head valid off", false);
    const auto last_tracked = samples;
    unsigned frames_without_tracking = 0;
    player.each_frame = [&] { ++frames_without_tracking; };
    player.ShowUntil("the simulator did not step through tracking loss", [&] { return frames_without_tracking >= 4; });
    player.each_frame = {};
    Check(samples == last_tracked, "invalid views produce no tracked samples");

    player.Command("head pose 1 1.55 -0.7 0 0 0\nhand l grip pose .75 1.10 -1.1 0 0 0\nhead valid on");
    const auto left_aligned = [&] {
        return latest.position && hands.grips[0] &&
               Near(core::Length(hands.grips[0]->position - *latest.position - core::Vec3{-.25f, -.45f, -.4f}), 0);
    };
    Check(epoch != before_loss && origin == initial_origin && latest.position &&
          Near(core::Length(*latest.position - core::Vec3{1, -.15f, -.7f}), 0) && left_aligned(),
          "tracking interruption alone preserves the head and hand reference");
    const auto before_change = epoch;
    player.Command("recenter");
    Check(epoch != before_change && origin != initial_origin && Centered(latest) && left_aligned(),
          "after a reference-space change the new head origin immediately becomes neutral for both streams");
    player.Command("head pose 1.015 1.56 -0.72 0 -9 0");
    Check(latest.rotation && latest.position && Near(latest.position->x, 0.015f) &&
              Near(latest.position->y, 0.01f) && Near(latest.position->z, -0.02f) && !Near(latest.rotation->x, 0),
          "subsequent tracking contains only motion from the reacquired pose");
    studio.Leave();
}
