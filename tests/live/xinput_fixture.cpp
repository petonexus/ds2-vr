// The pad seen by the headless test, independent of controllers plugged into the test machine.
#include <windows.h>
#include <Xinput.h>
#include <atomic>

#pragma comment(linker, "/export:XInputGetState=FixtureGetState")

namespace {
std::atomic<bool> physical = false, start = false;
std::atomic<DWORD> packet = 41;
}

extern "C" __declspec(dllexport) void WINAPI FixturePhysical(BOOL enabled) {
    physical = enabled != FALSE;
}

extern "C" __declspec(dllexport) void WINAPI FixtureStart(BOOL down) {
    if (start.exchange(down != FALSE) != (down != FALSE)) ++packet;
}

extern "C" __declspec(noinline) DWORD WINAPI FixtureGetState(DWORD index, XINPUT_STATE* state) {
    if (!state) return ERROR_BAD_ARGUMENTS;
    if (index > 1 || !physical.load()) return ERROR_DEVICE_NOT_CONNECTED;
    state->dwPacketNumber = packet + index;
    state->Gamepad = {};
    state->Gamepad.wButtons = XINPUT_GAMEPAD_B;
    if (start) state->Gamepad.wButtons |= XINPUT_GAMEPAD_START;
    state->Gamepad.bLeftTrigger = 77;
    state->Gamepad.sThumbLX = 15000;
    state->Gamepad.sThumbLY = 24000;
    return ERROR_SUCCESS;
}
