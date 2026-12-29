#include "xr/vibrator.h"

#include <cmath>

#include "fake_input.h"

namespace {

using fake::Require;
using fake::world;

std::size_t Pulses() { return world.Count("apply_haptic"); }
std::size_t Stops() { return world.Count("stop_haptic"); }

void TestBothHands() {
    fake::Reset();
    std::string error;
    const auto touch = xr::TouchInput::Open(fake::Api(), fake::HandleFrom<XrInstance>(1), fake::HandleFrom<XrSession>(2),
                                            fake::HandleFrom<XrSpace>(3), error);
    xr::ControllerFrame frame;
    Require(touch && touch->Update(123, frame, error), "the controllers are read");
    xr::Vibrator vibrator;
    vibrator.Give(*touch, frame, {}, 1000);
    Require(Pulses() == 0 && Stops() == 0, "a game that asks for nothing costs no call");

    vibrator.Give(*touch, frame, {1, 1}, 1010);
    Require(Pulses() == 2 && world.last_vibration.amplitude == 1.0f && world.last_vibration.frequency == 0.0f &&
                world.last_vibration.duration == 100'000'000,
            "both hands feel it for a tenth of a second, at the pitch the runtime finds best");
    vibrator.Give(*touch, frame, {}, 1020);
    Require(Pulses() == 2 && Stops() == 2, "and stop as soon as the game lets go");
    vibrator.Give(*touch, frame, {0.5f, 0}, 1030);
    Require(Pulses() == 3 && world.last_haptic_hand == "/user/hand/left", "the left motor is for the left hand");
    vibrator.Give(*touch, frame, {0, 0.5f}, 1040);
    Require(Pulses() == 4 && Stops() == 3 && world.last_haptic_hand == "/user/hand/right", "and the right one for the right hand");
    vibrator.Give(*touch, frame, {}, 1050);

    // A lost hand is stopped, the other one goes on. It joins again when it is back.
    vibrator.Give(*touch, frame, {1, 1}, 1100);
    const auto pulses = Pulses(), stops = Stops();
    world.locations[{"grip_pose", "/user/hand/left"}] = {XR_TYPE_SPACE_LOCATION};
    Require(touch->Update(124, frame, error) && !frame.pose.left.grip.valid, "the left hand is lost");
    vibrator.Give(*touch, frame, {1, 1}, 1110);
    Require(Stops() == stops + 1 && world.last_haptic_hand == "/user/hand/left", "a lost hand is stopped");
    vibrator.Give(*touch, frame, {1, 1}, 1160);
    Require(Pulses() == pulses + 1 && world.last_haptic_hand == "/user/hand/right", "the other one goes on alone");
    world.locations.clear();
    Require(touch->Update(125, frame, error) && frame.pose.left.grip.valid, "the left hand is back");
    vibrator.Give(*touch, frame, {1, 1}, 1165);
    Require(Pulses() == pulses + 2 && world.last_haptic_hand == "/user/hand/left", "and vibrates again");

    // Without the focus.
    world.sync_result = XR_SESSION_NOT_FOCUSED;
    touch->Update(126, frame, error);
    vibrator.Give(*touch, frame, {1, 1}, 1170);
    Require(Stops() == stops + 3 && Pulses() == pulses + 2, "another program has the focus: both are stopped");
    world.sync_result = XR_SUCCESS;
    touch->Update(127, frame, error);
    vibrator.Give(*touch, frame, {1, 1}, 1180);
    Require(Pulses() == pulses + 4, "with it both go on");
    vibrator.Stop(*touch);
    vibrator.Stop(*touch);
    Require(Stops() == stops + 5, "the end of the session stops both, once");
}

// The mod's ticks: felt as they are on a still hand, over the game's vibration, and never on a hand that is not there.
void TestTicks() {
    fake::Reset();
    std::string error;
    const auto touch = xr::TouchInput::Open(fake::Api(), fake::HandleFrom<XrInstance>(1), fake::HandleFrom<XrSession>(2),
                                            fake::HandleFrom<XrSpace>(3), error);
    xr::ControllerFrame frame;
    Require(touch && touch->Update(123, frame, error), "the controllers are read");
    xr::Vibrator vibrator;
    vibrator.Give(*touch, frame, {}, 1000, {{0.3f, 25}, {}});
    Require(Pulses() == 1 && world.last_haptic_hand == "/user/hand/left" && world.last_vibration.amplitude == 0.3f &&
                world.last_vibration.duration == 25'000'000, "a tick is felt in its hand, as strong and as long as it is");
    vibrator.Give(*touch, frame, {}, 1010);
    vibrator.Give(*touch, frame, {}, 1030);
    Require(Pulses() == 1 && Stops() == 0, "and ends by itself");

    vibrator.Give(*touch, frame, {1, 1}, 2000);
    vibrator.Give(*touch, frame, {1, 1}, 2010, {{}, {0.3f, 25}});
    Require(Pulses() == 4 && world.last_haptic_hand == "/user/hand/right" && world.last_vibration.amplitude == 1.0f &&
                world.last_vibration.duration == 25'000'000, "over the game's vibration a tick is as strong as the game");
    vibrator.Give(*touch, frame, {1, 1}, 2040);
    Require(Pulses() == 5 && world.last_haptic_hand == "/user/hand/right" && world.last_vibration.duration == 100'000'000,
            "and the game's comes back the moment it is over");
    vibrator.Give(*touch, frame, {}, 2050);
    vibrator.Give(*touch, frame, {}, 2850, {{0.3f, 25, 95}, {}});

    world.locations[{"grip_pose", "/user/hand/left"}] = {XR_TYPE_SPACE_LOCATION};
    Require(touch->Update(124, frame, error) && !frame.pose.left.grip.valid, "the left hand is lost");
    const auto pulses = Pulses();
    vibrator.Give(*touch, frame, {}, 3000, {{0.3f, 25}, {}});
    Require(Pulses() == pulses, "a hand that is not there feels no tick");
    world.locations.clear();
    Require(touch->Update(125, frame, error), "the hand is back");
    vibrator.Give(*touch, frame, {}, 4000, {{0.15f, 20}, {}});
    vibrator.Stop(*touch);
    Require(Stops() == 3 && world.last_haptic_hand == "/user/hand/left", "the end of the session stops a tick too");
}

// The player's strength scales what the hand feels, the game's vibration and the ticks alike, within its bounds.
void TestStrength() {
    fake::Reset();
    std::string error;
    const auto touch = xr::TouchInput::Open(fake::Api(), fake::HandleFrom<XrInstance>(1), fake::HandleFrom<XrSession>(2),
                                            fake::HandleFrom<XrSpace>(3), error);
    xr::ControllerFrame frame;
    Require(touch && touch->Update(123, frame, error), "the controllers are read");
    xr::Vibrator vibrator;
    const auto felt = [] { return world.last_vibration.amplitude; };
    const auto near = [&](float expected) { return std::fabs(felt() - expected) < 1e-5f; };
    vibrator.SetStrength(0.5f);
    vibrator.Give(*touch, frame, {}, 1000, {{0.4f, 25}, {}});
    Require(near(0.2f), "half the strength, half the tick");
    vibrator.Give(*touch, frame, {}, 1100, {});
    vibrator.Give(*touch, frame, {1, 0}, 1200);
    Require(near(0.5f), "and half the game's vibration, after its curve");
    vibrator.Give(*touch, frame, {}, 1300);

    vibrator.SetStrength(1.5f);
    vibrator.Give(*touch, frame, {}, 2000, {{0.4f, 25}, {}});
    Require(near(0.6f), "more than full makes a tick stronger");
    vibrator.Give(*touch, frame, {}, 2100);
    vibrator.Give(*touch, frame, {1, 0}, 2200);
    Require(felt() == 1.0f, "but never past what the controller can do");
    vibrator.Give(*touch, frame, {}, 2300);

    vibrator.SetStrength(0.01f);
    vibrator.Give(*touch, frame, {}, 3000, {{0.5f, 25}, {}});
    Require(near(0.05f), "the weakest is a tenth");
    vibrator.SetStrength(9.0f);
    vibrator.Give(*touch, frame, {}, 3100, {{0.5f, 25}, {}});
    Require(near(0.75f), "and the strongest one and a half");
    vibrator.SetStrength(std::nanf(""));
    vibrator.Give(*touch, frame, {}, 3200, {{0.5f, 25}, {}});
    Require(near(0.5f), "a strength that is no number is full");
}

}  // namespace

int main() {
    TestBothHands();
    TestTicks();
    TestStrength();
    return 0;
}
