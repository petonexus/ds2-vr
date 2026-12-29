// The controllers against the simulator: the poses follow the commands, each input arrives on its own hand, letting go
// returns it to zero, and a pulse is accepted. No headset, no game, no window.
#include "harness.h"
#include "xr/touch_input.h"

using namespace sim;

namespace {

std::string Show(const xr::HandInput& i) {
    char text[256];
    std::snprintf(text, sizeof text,
        "active=%d trigger=%.2f squeeze=%.2f stick=(%.2f,%.2f) click=%d primary=%d secondary=%d menu=%d thumb=%d",
                  i.active, i.trigger, i.squeeze, i.stick_x, i.stick_y, i.stick_click, i.primary, i.secondary, i.menu,
                  i.thumb_touch);
    return text;
}

bool Same(const xr::HandInput& a, const xr::HandInput& b) {
    return a.active == b.active && Near(a.trigger, b.trigger) && Near(a.squeeze, b.squeeze) && Near(a.stick_x,
        b.stick_x) &&
           Near(a.stick_y, b.stick_y) && a.stick_click == b.stick_click && a.primary == b.primary &&
           a.secondary == b.secondary && a.menu == b.menu && a.thumb_touch == b.thumb_touch;
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 0.002f; }

core::Vec3 Forward(const xr::HandPose& pose) { return core::Rotate(pose.pose.orientation, {0, 0, -1}); }

}  // namespace

int main() {
    Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    std::string error;
    const auto runtime = xr::Runtime::Open("ds2vr hands test", error);
    if (!runtime) Fail(error);
    Gpu gpu(runtime->adapter(), runtime->feature_level());
    auto session = xr::Session::Open(*runtime, gpu.device.Get(), gpu.queue.Get(), error);
    if (!session) Fail(error);

    // The actions are attached once, after the session exists and before it is polled for the first time.
    const auto input =
        xr::TouchInput::Open(xr::LoaderInputApi(), runtime->instance(), session->handle(), session->space(), error);
    if (!input) Fail(error);
    Check(input->profiles_suggested() == xr::ControllerProfiles().size(),
        "the simulator takes the bindings of every profile");

    xr::ControllerFrame frame;
    Player player(*session, [&](const xr::StereoFrame& stereo) {
        gpu.FillEyes(stereo.image, static_cast<DXGI_FORMAT>(session->plan().color_format), {{1, 0, 0, 1}, {0, 0, 1,
            1}});
        std::string failure;
        if (!input->Update(stereo.display_time, frame, failure)) Fail(failure);
        return true;
    });
    player.ShowUntil("the controllers get the focus", [&] { return frame.focused; });
    Check(frame.input.left.active && frame.input.right.active, "both controllers are on");

    // Poses. The left hand is turned a quarter to the left and rolled a quarter, its aim 20 degrees above its grip; the
    // right one points its grip up and its aim 30 degrees off it.
    player.Command("head pose 0 1.7 0 0 0 0\nhand l aimtrim 20 0\nhand r aimtrim 30 0\n"
                   "hand l grip pose -0.3 1.1 -0.5 90 0 90\nhand r grip pose 0.3 1.2 -0.4 0 90 0");
    const xr::ControllerPoses& left = frame.pose.left;
    const xr::ControllerPoses& right = frame.pose.right;
    Check(left.grip.tracked && right.grip.tracked && left.aim.tracked && right.aim.tracked,
        "all four poses are tracked");
    Check(Near(left.grip.pose.position, {-0.3f, 1.1f, -0.5f}), "the left grip is where the left hand was sent");
    Check(Near(right.grip.pose.position, {0.3f, 1.2f, -0.4f}), "the right grip is where the right hand was sent");
    Check(Near(Forward(left.grip), {-1, 0, 0}), "the left grip turned a quarter to the left");
    Check(Near(core::Rotate(left.grip.pose.orientation, {1, 0, 0}), {0, -1, 0}),
        "and rolled a quarter, its right side down");
    Check(Near(Forward(right.grip), {0, 1, 0}), "the right grip points up");
    Check(Near(Forward(left.aim), {-0.9397f, 0.0f, -0.3420f}),
        "the left aim is tilted 20 degrees from its grip, in the grip's own frame");
    Check(Near(Forward(right.aim), {0, 0.866f, 0.5f}), "the right aim points 30 degrees off its grip");
    Check(Near(left.aim.pose.position, left.grip.pose.position), "the aim is held where the grip is");

    // One hand moves; the other does not.
    player.Command("hand l grip pos -0.6 1.3 -0.2");
    Check(Near(frame.pose.left.grip.pose.position, {-0.6f, 1.3f, -0.2f}), "the left hand moved");
    Check(Near(frame.pose.right.grip.pose.position, {0.3f, 1.2f, -0.4f}) && Near(Forward(frame.pose.right.grip), {0, 1,
        0}),
          "the right hand stayed");
    player.Command("hand r valid off");
    Check(!frame.pose.right.grip.valid && frame.pose.left.grip.valid,
        "a controller the simulator loses is not valid, the other is");
    player.Command("hand r valid on");
    Check(frame.pose.right.grip.tracked, "and it is tracked again when it comes back");

    // Inputs, each hand on its own.
    xr::HandInput idle;
    idle.active = true;
    const auto expect = [&](const char* what, const xr::HandInput& left_wanted, const xr::HandInput& right_wanted) {
        const bool ok = Same(frame.input.left, left_wanted) && Same(frame.input.right, right_wanted);
        if (!ok) {
            std::printf("left  got %s\nleft  want %s\nright got %s\nright want %s\n", Show(frame.input.left).c_str(),
                        Show(left_wanted).c_str(), Show(frame.input.right).c_str(), Show(right_wanted).c_str());
        }
        Check(ok, what);
    };
    player.Command("input clear");
    expect("nothing is pressed", idle, idle);

    xr::HandInput l = idle, r = idle;
    r.trigger = 0.75f;
    r.stick_x = 0.25f;
    r.stick_y = -0.5f;
    r.primary = true;  // A
    r.thumb_touch = true;
    l.squeeze = 0.5f;
    l.stick_click = true;
    l.secondary = true;  // Y
    player.Command("trigger r 0.75\ngrip l 0.5\nstick r 0.25 -0.5\nclick l down\nbtn a down\nbtn y down\nthumbrest r on");
    expect("trigger, stick, A and the thumbrest arrive on the right, grip, click and Y on the left", l, r);

    l = r = idle;
    l.trigger = 0.25f;
    l.stick_x = -1.0f;
    l.stick_y = 1.0f;
    l.primary = true;  // X
    l.menu = true;
    l.thumb_touch = true;
    r.squeeze = 1.0f;
    r.stick_click = true;
    r.secondary = true;  // B
    player.Command("input clear\ntrigger l 0.25\ngrip r 1\nstick l -1 1\nclick r down\n"
                   "btn x down\nbtn b down\nbtn menu down\nthumbrest l on");
    expect("the same on the other hands; the menu button is the left controller's only", l, r);

    player.Command("input clear");
    expect("letting go returns every value to zero", idle, idle);

    // Vibration: what each controller was told, as the simulator says.
    const auto told = [](const char* hand, const char* what) {
        const auto state = ReadShared(RunFolder() / "state.json");
        const auto at = state.find(std::string("\"haptic") + hand + "\":");
        return at != std::string::npos && state.substr(at, state.find('}', at) - at).find(what) != std::string::npos;
    };
    Check(input->Pulse(xr::Hand::Right, 0.5f, 300'000'000), "a pulse on the right controller is accepted");
    Check(input->Pulse(xr::Hand::Left, 1.0f, 20'000'000, 160.0f), "a pulse on the left controller is accepted");
    player.ShowUntil("the right controller to vibrate", [&] { return told("R", "\"on\": true") && told("R", "\"amplitude\": 0.5000"); });
    player.ShowUntil("the short pulse on the left to end by itself", [&] {
        return told("L", "\"on\": false, \"applied\": 1, \"stopped\": 0, \"amplitude\": 1.0000") && told("L", "\"frequencyHz\": 160.0");
    });
    Check(input->StopPulse(xr::Hand::Right), "a pulse is stopped");
    player.ShowUntil("the right controller to be still", [&] { return told("R", "\"on\": false, \"applied\": 1, \"stopped\": 1"); });

    // Losing the focus empties the frame; regaining it brings the held values back.
    player.Command("trigger r 1");
    Check(frame.focused && frame.input.right.trigger == 1.0f, "the trigger is held");
    player.Command("focus lose");
    player.ShowUntil("the focus is lost", [&] { return !frame.focused; });
    Check(!frame.input.right.active && frame.input.right.trigger == 0.0f && !frame.pose.right.grip.valid,
          "without the focus there is no input and no pose");
    player.Command("focus regain");
    player.ShowUntil("the focus is back", [&] { return frame.focused; });
    Check(frame.input.right.trigger == 1.0f && frame.pose.right.grip.tracked,
        "with it the held trigger and the pose are back");

    Check(player.state("framesDiscarded") == 0, "no frame was lost");
    player.Leave();
    return 0;
}
