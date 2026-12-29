// While VR is on the gamepad stays the device in use, so the game never silences its vibration for a mouse that moved.
#pragma once

#include "core/live.h"

namespace ds2 {

// Where the game keeps its devices: found by signature in the game, a stand-in's own in a test.
struct DevicePlaces {
    void* update = nullptr;      // decima::kDevicesUpdate
    const void* load = nullptr;  // decima::kInputManagerLoad
    void* lock = nullptr;        // decima::kLockDevice
};

// Hooks the game's update of its devices, once per version: the game's own places, or those given. Nothing is held when a
// place is missing.
void FollowDevices(const live::Host& host);
void FollowDevices(const live::Host& host, const DevicePlaces& places);

// Once per frame of the game: whether VR wants the gamepad now. The update locks and frees on the game's own thread.
void WantGamepad(bool wanted);

// The mod stops, and no call of the game is inside: frees a held player at once, without the game's help.
void StopDevices();

// For `rumble`: the player held to the gamepad, or -1, and the device that player used last, or -1.
struct GamepadReport {
    int held = -1, last = -1;
};
GamepadReport ReportGamepad();

}  // namespace ds2
