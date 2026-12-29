#include "xr/hand_spaces.h"

#include <limits>

#include "fake_input.h"
#include "xr/action_sync.h"

namespace {

using fake::Require;
using fake::world;

const XrInstance kInstance = fake::HandleFrom<XrInstance>(0x1000);
const XrSession kSession = fake::HandleFrom<XrSession>(0x2000);
const XrSpace kBase = fake::HandleFrom<XrSpace>(0x3000);
const std::string kLeft = "/user/hand/left";
const std::string kRight = "/user/hand/right";

// Actions created and attached, as the spaces need them.
xr::ActionProfile AttachedProfile() {
    xr::ActionProfile profile;
    xr::ActionSession session;
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::Ready &&
                xr::AttachActions(fake::Api(), kSession, profile, &session) == xr::SyncStatus::Attached,
            "the profile is attached");
    return profile;
}

void TestCreateAndDestroy() {
    fake::Reset();
    const xr::ActionProfile profile = AttachedProfile();
    xr::HandSpaces spaces;
    Require(xr::CreateHandSpaces(fake::Api(), kSession, profile, &spaces) == xr::SpaceStatus::Ready &&
        world.spaces.size() == 4,
            "a grip and an aim space for each hand");
    const auto follows = [&](XrSpace space) { return world.spaces[fake::ValueOf(space) - 1]; };
    Require(follows(spaces.grip.left) == fake::Key{"grip_pose", kLeft} &&
        follows(spaces.aim.left) == fake::Key{"aim_pose", kLeft} &&
                follows(spaces.grip.right) == fake::Key{"grip_pose", kRight} &&
                follows(spaces.aim.right) == fake::Key{"aim_pose", kRight},
            "each space follows the action and the hand it is named for");

    xr::DestroyHandSpaces(fake::Api(), &spaces);
    Require(world.CountPrefix("destroy_space") == 4 && spaces.status == xr::SpaceStatus::Inactive &&
                spaces.grip.left == XR_NULL_HANDLE && spaces.aim.right == XR_NULL_HANDLE,
            "all four spaces are destroyed");
    xr::DestroyHandSpaces(fake::Api(), &spaces);
    Require(world.CountPrefix("destroy_space") == 4, "destroyed spaces are not destroyed again");
}

void TestFailureRollsBack() {
    fake::Reset();
    const xr::ActionProfile profile = AttachedProfile();
    xr::HandSpaces spaces;
    world.fail_create_space = 3;
    Require(xr::CreateHandSpaces(fake::Api(), kSession, profile, &spaces) == xr::SpaceStatus::CreateFailed &&
                spaces.xr_result == XR_ERROR_RUNTIME_FAILURE && world.CountPrefix("destroy_space") == 2 &&
                spaces.grip.left == XR_NULL_HANDLE && spaces.aim.left == XR_NULL_HANDLE &&
                    spaces.grip.right == XR_NULL_HANDLE,
            "a failed space rolls back the ones before it, and none is destroyed that was not made");
    xr::ActionProfile none;
    Require(xr::CreateHandSpaces(fake::Api(), kSession, none, &spaces) == xr::SpaceStatus::InvalidInput &&
                xr::CreateHandSpaces(fake::Api(), XR_NULL_HANDLE, profile, &spaces) == xr::SpaceStatus::InvalidInput,
            "a profile that is not ready, or no session, is refused");
}

void TestLocate() {
    fake::Reset();
    const xr::ActionProfile profile = AttachedProfile();
    xr::HandSpaces spaces;
    xr::CreateHandSpaces(fake::Api(), kSession, profile, &spaces);
    world.locations[{"grip_pose", kLeft}] = fake::Valid(1, 2, 3);
    world.locations[{"aim_pose", kLeft}] = fake::Valid(4, 5, 6);
    world.locations[{"grip_pose", kRight}] = fake::Valid(7, 8, 9);
    world.locations[{"aim_pose", kRight}] = fake::Valid(10, 11, 12);
    xr::PerHand<xr::ControllerPoses> poses;
    Require(xr::LocateHands(fake::Api(), spaces, kBase, 123, &poses) == XR_SUCCESS && world.Count("locate") == 4,
            "four spaces are located");
    Require(poses.left.grip.valid && poses.left.grip.tracked && poses.left.grip.pose.position.x == 1.0f &&
                poses.left.aim.pose.position.y == 5.0f && poses.right.grip.pose.position.z == 9.0f &&
                poses.right.aim.pose.position.x == 10.0f && poses.right.aim.pose.orientation.w == 1.0f,
            "each pose goes to its own hand and kind");

    // Valid but not tracked: the runtime is guessing, and the pose stays usable.
    XrSpaceLocation guess = fake::Valid(0.5f, 0, 0);
    guess.locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                          XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    world.locations[{"grip_pose", kRight}] = guess;
    XrSpaceLocation lost = fake::Valid(0.6f, 0, 0);
    lost.locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    world.locations[{"aim_pose", kRight}] = lost;
    XrSpaceLocation nan = fake::Valid(std::numeric_limits<float>::quiet_NaN(), 0, 0);
    world.locations[{"grip_pose", kLeft}] = nan;
    Require(xr::LocateHands(fake::Api(), spaces, kBase, 123, &poses) == XR_SUCCESS, "located again");
    Require(poses.right.grip.valid && !poses.right.grip.tracked && poses.right.grip.pose.position.x == 0.5f,
            "a position that is valid but not tracked is valid, not tracked");
    Require(!poses.right.aim.valid && !poses.right.aim.tracked, "a position that is not valid is not valid");
    Require(!poses.left.grip.valid && poses.left.aim.valid && poses.left.aim.tracked,
            "a pose that is not finite is not valid, and the others are not touched by it");
}

void TestLocateFailures() {
    fake::Reset();
    const xr::ActionProfile profile = AttachedProfile();
    xr::HandSpaces spaces;
    xr::CreateHandSpaces(fake::Api(), kSession, profile, &spaces);
    xr::PerHand<xr::ControllerPoses> poses;
    xr::LocateHands(fake::Api(), spaces, kBase, 123, &poses);
    Require(poses.left.grip.valid, "a first sample");

    world.locate_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::LocateHands(fake::Api(), spaces, kBase, 123, &poses) == XR_ERROR_RUNTIME_FAILURE &&
        !poses.left.grip.valid &&
                !poses.right.aim.valid,
            "a failed locate clears every pose: no half a sample");
    world.locate_result = XR_SUCCESS;
    const std::size_t located = world.Count("locate");
    Require(xr::LocateHands(fake::Api(), spaces, kBase, 0, &poses) == XR_ERROR_VALIDATION_FAILURE &&
                xr::LocateHands(fake::Api(), spaces, XR_NULL_HANDLE, 123, &poses) == XR_ERROR_VALIDATION_FAILURE &&
                xr::LocateHands(fake::Api(), xr::HandSpaces{}, kBase, 123, &poses) == XR_ERROR_VALIDATION_FAILURE &&
                world.Count("locate") == located && !poses.left.grip.valid,
            "no display time, no base space or no spaces: refused before any call");
}

}  // namespace

int main() {
    TestCreateAndDestroy();
    TestFailureRollsBack();
    TestLocate();
    TestLocateFailures();
    std::cout << "[PASS] The grip and aim of each hand are located on their own and never half a sample.\n";
}
