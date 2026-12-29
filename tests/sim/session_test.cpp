// The real session against the simulator: no headset, no game, no window.
// Draws red for the left eye and blue for the right, moves the head by command, and checks what the headset would show.
#include "harness.h"

using namespace sim;

int main() {
    Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    std::string error;
    const auto runtime = xr::Runtime::Open("ds2vr session test", error);
    if (!runtime) Fail(error);
    Gpu gpu(runtime->adapter(), runtime->feature_level());
    auto session = xr::Session::Open(*runtime, gpu.device.Get(), gpu.queue.Get(), error);
    if (!session) Fail(error);
    std::printf("picture per eye: %ux%u\n", session->plan().eye_width, session->plan().eye_height);

    Player player(*session, [&](const xr::StereoFrame& frame) {
        gpu.FillEyes(frame.image, static_cast<DXGI_FORMAT>(session->plan().color_format), {{1, 0, 0, 1}, {0, 0, 1, 1}});
        return true;
    });
    player.ShowUntil("no frames", [&] { return player.drawn() >= 10; });

    player.Command("ipd 64\nhead pose 0 1.7 0 0 0 0");
    const core::Pose before = core::HeadFromEyes(player.eyes());
    Check(Near(player.eyes().right.position.x - player.eyes().left.position.x, 0.064f),
          "the right eye is 64 mm to the right of the left one");

    player.Command("head pose 0.5 1.6 -0.25 0 0 0");
    const core::Vec3 moved = core::HeadFromEyes(player.eyes()).position - before.position;
    Check(Near(moved.x, 0.5f) && Near(moved.y, -0.1f) && Near(moved.z, -0.25f), "the head moves where it was sent");

    player.Command("head pose 0.5 1.6 -0.25 0 90 0");
    const core::Vec3 forward = core::Rotate(core::HeadFromEyes(player.eyes()).orientation, {0, 0, -1});
    Check(Near(forward.y, 1), "looking up turns the view up");
    Check(Near(core::EyeSeparation(player.eyes()), 0.064f), "turning does not change the eye separation");

    const auto [left, right] = player.Look("eyes");
    const Pixel l = left.center(), r = right.center();
    std::printf("left eye %u,%u,%u  right eye %u,%u,%u\n", l.red, l.green, l.blue, r.red, r.green, r.blue);
    Check(l.red > 250 && l.green < 5 && l.blue < 5, "the left eye sees the left picture");
    Check(r.blue > 250 && r.green < 5 && r.red < 5, "the right eye sees the right picture");
    Check(player.state("framesDiscarded") == 0, "no frame was lost");

    player.Leave();
    return 0;
}
