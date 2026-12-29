// Exercise the two private requests in the build with no command server or reloader.
#include <windows.h>
#include <Xinput.h>
#include <roapi.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "core/body_request.h"
#include "loader/controller_compatibility.h"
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
    const bool compatibility = argc == 3 && std::wstring_view(argv[2]) == L"--compatibility";
    Check(argc == 2 || compatibility, "XInput fixture required, optionally followed by --compatibility");
    const auto fixture = LoadLibraryW(argv[1]);
    Check(fixture != nullptr, "load the disconnected stand-in");
    const auto poll = reinterpret_cast<decltype(&XInputGetState)>(GetProcAddress(fixture, "XInputGetState"));
    Check(poll != nullptr, "XInput can be read");
    const auto physical = reinterpret_cast<void (WINAPI*)(BOOL)>(GetProcAddress(fixture, "FixturePhysical"));
    Check(physical != nullptr, "the Xbox fixture can connect");
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM starts");
    const auto factory = [](const wchar_t* name) {
        Microsoft::WRL::ComPtr<IUnknown> found;
        return RoGetActivationFactory(Microsoft::WRL::Wrappers::HStringReference(name).Get(), IID_PPV_ARGS(&found));
    };
    Check(SUCCEEDED(factory(L"Windows.Gaming.Input.Gamepad")) && !ds2vr::BlockedGamepadRequests(),
          "gamepad discovery works normally before enabling compatibility");
    std::string why;
    if (compatibility) {
        const bool installed = ds2vr::PreferXInput(why);
        Check(installed, why.c_str());
        Check(ds2vr::PreferXInput(why), "enabling compatibility twice leaves one filter");
        Check(factory(L"Windows.Gaming.Input.Gamepad") == REGDB_E_CLASSNOTREG &&
              factory(L"Windows.Gaming.Input.RawGameController") == REGDB_E_CLASSNOTREG &&
              SUCCEEDED(factory(L"Windows.Foundation.Uri")) && ds2vr::BlockedGamepadRequests() == 2,
              "only Windows.Gaming.Input requests are blocked");
    }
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
    physical(TRUE);
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B) &&
          state.Gamepad.sThumbLY == 24000 && state.Gamepad.sThumbRX == -17000,
          "Xbox and VR buttons coexist and a physical stick still takes priority");
    Check(poll(1, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == XINPUT_GAMEPAD_B, "other Xbox slots stay available");
    physical(FALSE);
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.sThumbLY == 20000 && state.Gamepad.wButtons == XINPUT_GAMEPAD_A,
          "VR still works when the Xbox controller disconnects");
    Check(ask("viewpoint on").find("\"owned\": true") != std::string::npos && enabled, "take the camera on a game frame");
    Check(ask("viewpoint status").find("\"menu_clear\": true") != std::string::npos, "can witness exploration");
    Check(ask("viewpoint off").find("\"owned\": false") != std::string::npos && !enabled, "release the camera");
    Check(ask("pad xr end " + std::to_string(id)).find("\"ok\": true") != std::string::npos, "give the controller back");
    Check(poll(0, &state) == ERROR_SUCCESS && !state.Gamepad.wButtons && poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "neutral release");
    Check(factory(L"Windows.Gaming.Input.Gamepad") == (compatibility ? REGDB_E_CLASSNOTREG : S_OK),
          "starting and stopping VR leaves the chosen input mode in place");
}
