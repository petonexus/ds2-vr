// Exercise the two private requests in the build with no command server or reloader.
#include <windows.h>
#include <Xinput.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>

#include "core/body_request.h"
#include "loader/host.h"
#include "loader/live/pad.h"
#include "loader/live/viewpoint.h"

namespace {
const live::Host* frames = nullptr;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "player controls: %s\n", what);
    std::exit(1);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 2, "XInput fixture required");
    const auto fixture = LoadLibraryW(argv[1]);
    Check(fixture != nullptr, "load the disconnected stand-in");
    const auto poll = reinterpret_cast<decltype(&XInputGetState)>(GetProcAddress(fixture, "XInputGetState"));
    Check(poll != nullptr, "XInput can be read");
    auto& log = *new ds2vr::Log;
    auto& host = *new ds2vr::Host(log, L"", {}, {});
    std::atomic<bool> enabled = false;
    auto& camera = *new ds2vr::Viewpoint(host,
        [&](int write, std::uintptr_t previous) -> std::optional<ds2vr::Viewpoint::Reading> {
            if (previous && previous != 12) return {};
            if (write >= 0) enabled = write != 0;
            return ds2vr::Viewpoint::Reading{12, enabled};
        }, [] { return ds2vr::Viewpoint::Input{true, false, true}; });
    const auto ask = [&](std::string_view text) { return ds2vr::PlayerInput(camera, text); };
    static constexpr live::Mod mod{
        [](const live::Host& next, char*, std::size_t) { frames = &next; return true; }, [] {}, nullptr};
    std::string why;
    Check(host.Change({&mod, nullptr, 1, {}}, why), "start frame source");
    std::jthread loop([](std::stop_token stop) {
        while (!stop.stop_requested()) {
            frames->frame();
            Sleep(1);
        }
    });

    for (const auto command : {"pad b 500", "job abc", "reload", "pad hold 4000", "viewpoint arm", "viewpoint toggle"})
        Check(ask(command).find("\"ok\": false") != std::string::npos, "no laboratory commands");
    const auto id = core::LeaseId(ask("pad xr begin 6000"));
    Check(id != 0, "lease for the VR hands");
    XINPUT_STATE state{};
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == 0, "begins neutral");
    const auto controls = core::PadRequest(std::to_string(id),
        {GetTickCount64(), {{0, 20000}, {-17000, 0}}, core::PadKeys{core::kPadA, 11, 22}});
    Check(ask(controls).find("\"ok\": true") != std::string::npos, "complete XR sample");
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == XINPUT_GAMEPAD_A &&
          state.Gamepad.sThumbLY == 20000 && state.Gamepad.sThumbRX == -17000 &&
          state.Gamepad.bLeftTrigger == 11 && state.Gamepad.bRightTrigger == 22, "walk, turn, press and squeeze");
    Check(ask("viewpoint on").find("\"owned\": true") != std::string::npos && enabled, "take the camera on a game frame");
    Check(ask("viewpoint status").find("\"menu_clear\": true") != std::string::npos, "can witness exploration");
    Check(ask("viewpoint off").find("\"owned\": false") != std::string::npos && !enabled, "release the camera");
    Check(ask("pad xr end " + std::to_string(id)).find("\"ok\": true") != std::string::npos, "give the controller back");
    Check(poll(0, &state) == ERROR_SUCCESS && !state.Gamepad.wButtons && poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "neutral release");
}
