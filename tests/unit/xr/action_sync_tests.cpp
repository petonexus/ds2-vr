#include "xr/action_sync.h"

#include <cmath>
#include <limits>

#include "fake_input.h"

namespace {

using fake::Require;
using fake::world;

const XrInstance kInstance = fake::HandleFrom<XrInstance>(0x1000);
const XrSession kSession = fake::HandleFrom<XrSession>(0x2000);
const std::string kLeft = "/user/hand/left";
const std::string kRight = "/user/hand/right";

xr::ActionProfile Profile() {
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::Ready,
        "the profile is created");
    return profile;
}

bool Same(const xr::HandInput& a, const xr::HandInput& b) {
    return a.active == b.active && a.trigger == b.trigger && a.squeeze == b.squeeze && a.stick_x == b.stick_x &&
           a.stick_y == b.stick_y && a.stick_click == b.stick_click && a.primary == b.primary &&
           a.secondary == b.secondary && a.menu == b.menu && a.thumb_touch == b.thumb_touch;
}

void TestAttach() {
    fake::Reset();
    const xr::ActionProfile profile = Profile();
    xr::ActionSession state;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::InvalidInput && world.Count("sync") == 0,
            "nothing is read before the attach");
    Require(xr::AttachActions(fake::Api(), kSession, profile, &state) == xr::SyncStatus::Attached && state.attached &&
                world.Count("attach") == 1,
            "a ready profile attaches");
    Require(xr::AttachActions(fake::Api(), kSession, profile, &state) == xr::SyncStatus::Attached &&
                world.Count("attach") == 1,
            "to the same session it attaches once");
    Require(xr::AttachActions(fake::Api(), fake::HandleFrom<XrSession>(0x3000), profile, &state) ==
                xr::SyncStatus::InvalidState && world.Count("attach") == 1,
            "a profile does not move to another session");

    fake::Reset();
    const xr::ActionProfile again = Profile();
    xr::ActionSession refused;
    world.attach_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::AttachActions(fake::Api(), kSession, again, &refused) == xr::SyncStatus::AttachFailed &&
        !refused.attached &&
                refused.xr_result == XR_ERROR_RUNTIME_FAILURE,
            "a refused attach is reported and leaves the state unattached");
    xr::ActionProfile none;
    Require(xr::AttachActions(fake::Api(), kSession, none, &refused) == xr::SyncStatus::InvalidInput &&
                xr::AttachActions(fake::Api(), XR_NULL_HANDLE, again, &refused) == xr::SyncStatus::InvalidInput,
            "a profile that is not ready, or no session, is refused");
}

void TestReadsEachHand() {
    fake::Reset();
    const xr::ActionProfile profile = Profile();
    xr::ActionSession state;
    xr::AttachActions(fake::Api(), kSession, profile, &state);
    world.floats[{"trigger", kRight}] = 0.75f;
    world.floats[{"squeeze", kLeft}] = 0.5f;
    world.vectors[{"thumbstick", kRight}] = {0.25f, -0.5f};
    world.booleans[{"thumbstick_click", kLeft}] = true;
    world.booleans[{"primary_button", kLeft}] = true;
    world.booleans[{"secondary_button", kRight}] = true;
    world.booleans[{"menu_button", kLeft}] = true;
    world.booleans[{"thumb_touch", kRight}] = true;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete && world.Count("sync") == 1,
            "the inputs are read");

    xr::HandInput left, right;
    left.active = right.active = true;
    left.squeeze = 0.5f;
    left.stick_click = true;
    left.primary = true;
    left.menu = true;
    right.trigger = 0.75f;
    right.stick_x = 0.25f;
    right.stick_y = -0.5f;
    right.secondary = true;
    right.thumb_touch = true;
    Require(Same(state.input.left, left), "the left hand reads its own values and none of the right's");
    Require(Same(state.input.right, right), "the right hand reads its own values and none of the left's");

    world.floats.clear();
    world.vectors.clear();
    world.booleans.clear();
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete &&
                Same(state.input.left, xr::HandInput{true}) && Same(state.input.right, xr::HandInput{true}),
            "letting go returns every value to zero, and the controllers stay active");
}

// With the thumb off it, a worn stick still says up to a quarter of its travel. That is no push, on a controller that feels touches.
void TestAWornStickRests() {
    fake::Reset();
    const xr::ActionProfile profile = Profile();
    xr::ActionSession state;
    xr::AttachActions(fake::Api(), kSession, profile, &state);
    const auto read = [&](float x, float y, bool thumb) {
        world.vectors[{"thumbstick", kLeft}] = {x, y};
        world.booleans[{"thumb_touch", kLeft}] = thumb;
        Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete, "the stick is read");
        return std::hypot(state.input.left.stick_x, state.input.left.stick_y);
    };
    Require(read(0.11f, 0, false) > 0.1f, "a controller that never reported a touch keeps every value");
    Require(read(0.15f, 0.1f, true) > 0.1f, "a thumb on the stick may push it a little");
    Require(read(0.11f, 0, false) == 0 && read(-0.2f, 0.15f, false) == 0, "a worn stick without a thumb is at rest");
    Require(read(0.6f, 0, false) > 0.5f, "a real push counts although its touch was missed");
    Require(state.input.right.stick_x == 0 && !state.input.right.thumb_known, "the other hand knows nothing of it");
}

void TestInactiveAndUnfocused() {
    fake::Reset();
    const xr::ActionProfile profile = Profile();
    xr::ActionSession state;
    xr::AttachActions(fake::Api(), kSession, profile, &state);
    world.floats[{"trigger", kLeft}] = 0.9f;  // a runtime may leave a stale value in an inactive action
    world.floats[{"trigger", kRight}] = 0.4f;
    world.booleans[{"menu_button", kLeft}] = true;
    world.no_controller.insert(kLeft);
    xr::SyncInput(fake::Api(), profile, &state);
    Require(!state.input.left.active && state.input.left.trigger == 0.0f && !state.input.left.menu,
            "a controller that is off reads inactive and zero, whatever the runtime left in its actions");
    Require(state.input.right.active && state.input.right.trigger == 0.4f, "the other one is unaffected");
    Require(state.input.left.menu_inactive, "its menu button is not one that was let go");

    world.no_controller.clear();
    xr::SyncInput(fake::Api(), profile, &state);
    Require(state.input.left.menu && !state.input.left.menu_inactive, "and is known again with the controller");
    world.unbound = {{"secondary_button", kLeft}, {"thumbstick_click", kRight}, {"trigger", kRight}, {"thumbstick", kRight}};
    world.booleans[{"secondary_button", kLeft}] = true;
    xr::SyncInput(fake::Api(), profile, &state);
    Require(state.input.left.active && state.input.left.secondary_inactive && !state.input.left.secondary &&
            !state.input.left.primary_inactive && state.input.right.active && state.input.right.click_inactive,
            "an unbound Y or stick is distinguishable from a release on an active controller");
    Require(state.input.right.trigger_inactive && !state.input.left.trigger_inactive && state.input.right.trigger == 0,
            "a missing trigger did not open in the player's hand");
    Require(state.input.right.stick_inactive && !state.input.left.stick_inactive && state.input.right.stick_x == 0,
            "an unbound axis cannot rearm a turn as a centred stick would");
    world.unbound.clear();
    world.sync_result = XR_SESSION_NOT_FOCUSED;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete &&
                state.sync_result == XR_SESSION_NOT_FOCUSED && Same(state.input.left, xr::HandInput{}) &&
                Same(state.input.right, xr::HandInput{}),
            "without the focus the sync succeeds, says so apart from the reads, and every input is inactive");
}

void TestFailuresKeepTheLastInput() {
    fake::Reset();
    const xr::ActionProfile profile = Profile();
    xr::ActionSession state;
    xr::AttachActions(fake::Api(), kSession, profile, &state);
    world.floats[{"trigger", kRight}] = 0.6f;
    xr::SyncInput(fake::Api(), profile, &state);
    Require(state.input.right.trigger == 0.6f, "a first read");

    world.sync_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncFailed &&
        state.input.right.trigger == 0.6f,
            "a failed sync leaves the last input");
    world.sync_result = XR_SUCCESS;
    world.get_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::ReadFailed &&
        state.input.right.trigger == 0.6f,
            "a failed read leaves the last input");
    world.get_result = XR_SUCCESS;

    const float kNan = std::numeric_limits<float>::quiet_NaN();
    world.floats[{"squeeze", kLeft}] = kNan;
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::ReadFailed &&
        state.input.right.trigger == 0.6f,
            "a trigger value that is not a number fails the read");
    world.floats[{"squeeze", kLeft}] = 0.0f;
    const XrVector2f sticks[] = {{kNan, 0.0f}, {0.0f, kNan}};
    for (const XrVector2f bad : sticks) {
        world.vectors[{"thumbstick", kRight}] = bad;
        Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::ReadFailed &&
            state.input.right.trigger == 0.6f,
                "a stick value that is not a number fails the read");
    }
    world.floats[{"squeeze", kLeft}] = 1.0001f;
    world.floats[{"trigger", kLeft}] = -0.1f;
    world.vectors[{"thumbstick", kRight}] = {-1.01f, 1.2f};
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete &&
        state.input.left.squeeze == 1.0f && state.input.left.trigger == 0.0f &&
        state.input.right.stick_x == -1.0f && state.input.right.stick_y == 1.0f &&
        state.input.right.trigger == 0.6f,
            "an overshoot stops at the end of the range and costs the other hand nothing");
    world.vectors[{"thumbstick", kRight}] = {-1.0f, 1.0f};
    Require(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete &&
        state.input.right.stick_x == -1.0f &&
                state.input.right.stick_y == 1.0f,
            "the ends of the range are valid");
    Require(std::string(xr::SyncStatusName(xr::SyncStatus::ReadFailed)) == "read_failed", "the status has a name");
}

}  // namespace

int main() {
    TestAttach();
    TestReadsEachHand();
    TestAWornStickRests();
    TestInactiveAndUnfocused();
    TestFailuresKeepTheLastInput();
    std::cout << "[PASS] Each hand's input is read on its own and a bad read never replaces a good one.\n";
}
