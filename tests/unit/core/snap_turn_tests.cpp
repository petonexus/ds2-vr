#include "core/snap_turn.h"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {

using core::SnapTurnConfig;
using core::SnapTurnState;
using core::UpdateSnapTurn;

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

void TestOneSnapPerPush() {
    SnapTurnState state;
    SnapTurnConfig config;
    auto step = UpdateSnapTurn(state, config, 0.9f, true);
    Require(step.fired && step.applied_degrees == 45 && step.total_degrees == 45, "a push to the right snaps +45");
    for (int i = 0; i < 30; ++i) {
        step = UpdateSnapTurn(state, config, 0.95f, true);
        Require(!step.fired && step.applied_degrees == 0, "a held stick never repeats");
    }
    Require(state.accumulated_degrees == 45, "one snap while held");
}

void TestHysteresis() {
    SnapTurnState state;
    SnapTurnConfig config;
    UpdateSnapTurn(state, config, 1.0f, true);
    // Between release (0.3) and engage (0.5): still disarmed.
    auto step = UpdateSnapTurn(state, config, 0.4f, true);
    Require(!step.fired && !state.armed, "0.4 does not arm again");
    step = UpdateSnapTurn(state, config, 0.6f, true);
    Require(!step.fired, "no snap without a release");
    step = UpdateSnapTurn(state, config, 0.3f, true);
    Require(state.armed && !step.fired, "letting go to 0.3 arms again");
    step = UpdateSnapTurn(state, config, -0.7f, true);
    Require(step.fired && step.applied_degrees == -45 && step.total_degrees == 0,
        "a snap to the left after the release");
    UpdateSnapTurn(state, config, 0.0f, true);
    step = UpdateSnapTurn(state, config, 0.49f, true);
    Require(!step.fired, "0.49 is under the engage point");
    step = UpdateSnapTurn(state, config, 0.5f, true);
    Require(step.fired, "0.5 is on it");
}

void TestWrap() {
    SnapTurnState state;
    SnapTurnConfig config;
    config.degrees = 90;
    for (int i = 0; i < 3; ++i) {
        UpdateSnapTurn(state, config, 1.0f, true);
        UpdateSnapTurn(state, config, 0.0f, true);
    }
    Require(state.accumulated_degrees == -90, "270 wraps to -90");
    UpdateSnapTurn(state, config, 1.0f, true);
    UpdateSnapTurn(state, config, 0.0f, true);
    Require(state.accumulated_degrees == 0, "360 wraps to 0");
    UpdateSnapTurn(state, config, -1.0f, true);
    UpdateSnapTurn(state, config, 0.0f, true);
    UpdateSnapTurn(state, config, -1.0f, true);
    Require(state.accumulated_degrees == 180, "-180 is shown as 180");
    Require(core::WrapSnapTurnDegrees(-180) == 180 && core::WrapSnapTurnDegrees(540) == 180 &&
                core::WrapSnapTurnDegrees(-181) == 179 && core::WrapSnapTurnDegrees(180) == 180 &&
                core::WrapSnapTurnDegrees(720) == 0 && core::WrapSnapTurnDegrees(-900) == 180,
            "the range is (-180, 180], however many turns it is given");
}

void TestOnlyWhenAllowed() {
    SnapTurnState state;
    state.accumulated_degrees = 45;
    SnapTurnConfig config;
    auto step = UpdateSnapTurn(state, config, 1.0f, false);
    Require(!step.fired && step.applied_degrees == 0, "no snap when turning is not allowed");
    Require(step.total_degrees == 45 && state.accumulated_degrees == 45, "the turn so far is kept");
    // A stick held through the end of the menu does not snap on the way out.
    step = UpdateSnapTurn(state, config, 1.0f, true);
    Require(!step.fired, "a stick held through a mode change does not snap when turning comes back");
    UpdateSnapTurn(state, config, 0.0f, true);
    step = UpdateSnapTurn(state, config, 1.0f, true);
    Require(step.fired && state.accumulated_degrees == 90, "after it is let go it snaps again");

    // A stick at rest while not allowed still disarms: it may be pushed before the first allowed sample.
    SnapTurnState fresh;
    UpdateSnapTurn(fresh, config, 0.0f, false);
    Require(!fresh.armed, "a moment that is not allowed always disarms");
    step = UpdateSnapTurn(fresh, config, 1.0f, true);
    Require(!step.fired, "the first allowed sample with the stick pushed never snaps");
    UpdateSnapTurn(fresh, config, 0.0f, true);
    step = UpdateSnapTurn(fresh, config, 1.0f, true);
    Require(step.fired, "a release seen while allowed arms it");
}

void TestOddInput() {
    SnapTurnState state;
    SnapTurnConfig config;
    auto step = UpdateSnapTurn(state, config, std::numeric_limits<float>::quiet_NaN(), true);
    Require(!step.fired && state.armed, "a stick that is not a number counts as centred");
    step = UpdateSnapTurn(state, config, std::numeric_limits<float>::infinity(), true);
    Require(!step.fired, "an infinite one never snaps");

    config.enabled = false;
    step = UpdateSnapTurn(state, config, 1.0f, true);
    Require(!step.fired && state.accumulated_degrees == 0, "a disabled snap turn never fires");
    config.enabled = true;
    UpdateSnapTurn(state, config, 0.0f, true);
    config.degrees = 5;
    step = UpdateSnapTurn(state, config, 1.0f, true);
    Require(step.applied_degrees == 15, "the angle is kept at 15 or more");
    UpdateSnapTurn(state, config, 0.0f, true);
    config.degrees = 400;
    step = UpdateSnapTurn(state, config, 1.0f, true);
    Require(step.applied_degrees == 90, "and at 90 or less");

    SnapTurnConfig inverted;
    inverted.engage = 0.3f;
    inverted.release = 0.5f;
    SnapTurnState fresh;
    Require(!core::SnapTurnThresholdsValid(inverted) && !UpdateSnapTurn(fresh, inverted, 1.0f, true).fired,
            "thresholds the wrong way round never snap");
    inverted.engage = 1.5f;
    inverted.release = 0.3f;
    Require(!core::SnapTurnThresholdsValid(inverted), "an engage point above 1 can never be reached");
}

}  // namespace

int main() {
    TestOneSnapPerPush();
    TestHysteresis();
    TestWrap();
    TestOnlyWhenAllowed();
    TestOddInput();
    std::cout << "[PASS] One snap per push of the stick, and none where turning is not allowed.\n";
}
