// What a game reading XInput gets from the pad commands, from the VR session's lease and from Start. A fake XInput DLL
// stands in for the pad, and the commands go straight to the host's handler. No graphics, no game.
#include <windows.h>
#include <Xinput.h>
#include <roapi.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>

#include "core/body_request.h"
#include "loader/live/command.h"
#include "loader/live/quiet.h"

namespace {

using namespace std::chrono_literals;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

bool Contains(const std::string& reply, const char* token) { return reply.find(token) != std::string::npos; }

template <typename Predicate>
void Wait(Predicate done, const char* what) {
    const auto end = std::chrono::steady_clock::now() + 2s;
    while (!done()) {
        Check(std::chrono::steady_clock::now() < end, what);
        std::this_thread::sleep_for(8ms);
    }
}

using PadSwitch = void (WINAPI*)(BOOL);
const live::Host* game_frames = nullptr;

struct CameraFixture {
    std::atomic<bool> flag = false;
    std::atomic<int> releases = 0;
    std::atomic<DWORD> frame_thread = 0;

    std::optional<ds2vr::Viewpoint::Reading> Access(int enable, std::uintptr_t expected) {
        Check(GetCurrentThreadId() == frame_thread, "Start handling never calls the camera on an XInput or pipe thread");
        if (expected && expected != 42) return {};
        if (enable >= 0) {
            flag = enable != 0;
            if (!enable) ++releases;
        }
        return ds2vr::Viewpoint::Reading{42, flag};
    }
};

void CheckStart(ds2vr::Live& live, CameraFixture& camera, decltype(&XInputGetState) poll, PadSwitch physical, PadSwitch start) {
    static constexpr ::live::Mod mod{
        [](const ::live::Host& host, char*, std::size_t) { game_frames = &host; return true; },
        [] {}, nullptr};
    std::string why;
    Check(live.host.Change({&mod, nullptr, 1, {}}, why), "start the headless viewpoint frame source");
    std::atomic<bool> pause = false, paused = false;
    std::jthread pump([&](std::stop_token stop) {
        camera.frame_thread = GetCurrentThreadId();
        while (!stop.stop_requested()) {
            if (pause) paused = true;
            else {
                paused = false;
                game_frames->frame();
            }
            std::this_thread::sleep_for(1ms);
        }
    });
    const auto pause_frames = [&] {
        pause = true;
        Wait([&] { return paused.load(); }, "pause the frame source before polling XInput");
    };
    const auto resume = [&] {
        pause = false;
        Wait([&] { return !paused.load(); }, "resume the frame source");
    };
    auto command = [&](const char* text) { return ds2vr::Respond(live, text); };
    const auto activate = [&] {
        Check(command("viewpoint on").find("\"owned\": true") != std::string::npos, "take ownership via the development command");
    };
    XINPUT_STATE state{};
    auto start_is_down = [&] {
        Check(poll(0, &state) == ERROR_SUCCESS, "read the physical pad");
        return (state.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
    };
    physical(TRUE);
    camera.flag = true;
    start(TRUE);
    Check(start_is_down() && camera.flag && !camera.releases, "an external camera keeps physical Start unchanged");
    start(FALSE);
    Check(!start_is_down(), "release physical Start");
    camera.flag = false;

    activate();
    pause_frames();
    start(TRUE);
    Check(!start_is_down() && camera.flag && state.Gamepad.wButtons == XINPUT_GAMEPAD_B &&
          state.Gamepad.bLeftTrigger == 77, "only Start waits for a confirmed frame release");
    const DWORD held_packet = state.dwPacketNumber;
    Check(poll(1, &state) == ERROR_SUCCESS && (state.Gamepad.wButtons & XINPUT_GAMEPAD_START),
          "controller one keeps the unmodified button");
    resume();
    Wait([&] { return start_is_down(); }, "the same held Start reaches the game after release");
    Check(!camera.flag && camera.releases == 1 && state.dwPacketNumber != held_packet,
          "publish a new packet only after clearing the camera");
    const DWORD delivered = state.dwPacketNumber;
    Check(start_is_down() && state.dwPacketNumber == delivered && camera.releases == 1,
          "a held button causes one release and one changed packet");
    start(FALSE);
    Check(!start_is_down(), "a forwarded Start releases normally");

    activate();
    pause_frames();
    start(TRUE);
    Check(!start_is_down(), "brief Start is held back");
    start(FALSE);
    Check(!start_is_down(), "a tap ending before the frame is not played back");
    resume();
    Wait([&] { return !camera.flag.load(); }, "a brief Start can still release the camera");
    Check(command("viewpoint status").find("\"owned\": false") != std::string::npos,
          "the frame finishes relinquishing ownership");
    Check(!start_is_down(), "no injected menu press after a tap");
    start(TRUE);
    Check(start_is_down(), "a new physical press opens normally");
    start(FALSE);
    Check(!start_is_down(), "release again");

    activate();
    pause_frames();
    start(TRUE);
    Check(!start_is_down(), "hold Start while the frame stalls");
    std::this_thread::sleep_for(300ms);
    Check(!start_is_down() && camera.flag, "the wait expires without passing Start through");
    resume();
    Check(!start_is_down() && camera.flag && camera.releases == 2, "an expired request cannot release or replay late");
    start(FALSE);
    Check(!start_is_down(), "expired Start waits for a new press");
    Check(command("viewpoint off").find("\"flag\": false") != std::string::npos, "finish with the feature off");
    camera.flag = true;
    start(TRUE);
    Check(start_is_down() && camera.flag && camera.releases == 3, "the installed hook still passes Start with an external camera");
    start(FALSE);
    Check(!start_is_down(), "release the external press");
    camera.flag = false;

    activate();
    pause_frames();
    start(TRUE);
    Check(!start_is_down(), "defer Start at the beginning of a reload");
    resume();
    Check(command("viewpoint status").find("\"owned\": false") != std::string::npos,
          "the frame cleared the camera before reloading");
    Check(live.reloader.viewpoint().BeforeReload(why), "begin the reload boundary");
    live.reloader.viewpoint().AfterReload();
    Check(!start_is_down(), "even confirmed Start is dropped across a reload");
    start(FALSE);
    Check(!start_is_down(), "release a press that did not cross the reload");
    physical(FALSE);

    activate();
    pause_frames();
    Check(command("pad start 500").find("\"ok\": true") != std::string::npos, "queue a development Start pulse");
    Check(poll(0, &state) == ERROR_SUCCESS && !(state.Gamepad.wButtons & XINPUT_GAMEPAD_START) && camera.flag,
          "development Start waits on the same camera release");
    resume();
    Wait([&] { return poll(0, &state) == ERROR_SUCCESS && (state.Gamepad.wButtons & XINPUT_GAMEPAD_START); },
         "the pending development Start reaches the game after release");
    Check(!camera.flag && command("pad cancel").find("\"ok\": true") != std::string::npos &&
          poll(0, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == 0 &&
          poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "the pulse cancels with a neutral poll and no held button");
}

// In a bench session a controller that a person holds must neither steer the game nor take its attention off ours.
void CheckAlone(ds2vr::Live& live, decltype(&XInputGetState) poll, PadSwitch physical) {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM starts");
    const auto factory = [](const wchar_t* name) {
        Microsoft::WRL::ComPtr<IUnknown> found;
        return RoGetActivationFactory(Microsoft::WRL::Wrappers::HStringReference(name).Get(), IID_PPV_ARGS(&found));
    };
    physical(TRUE);
    XINPUT_STATE state{};
    Check(poll(0, &state) == ERROR_SUCCESS && SUCCEEDED(factory(L"Windows.Gaming.Input.Gamepad")),
          "before, the real controller is there in both ways");
    std::string why;
    Check(ds2vr::OnlyVirtualPad(why), why.c_str());
    Check(factory(L"Windows.Gaming.Input.Gamepad") == REGDB_E_CLASSNOTREG &&
          factory(L"Windows.Gaming.Input.RawGameController") == REGDB_E_CLASSNOTREG, "Windows has no controllers for this process");
    Check(SUCCEEDED(factory(L"Windows.Foundation.Uri")), "and everything else as before");
    poll(0, &state);
    Check(poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED && poll(1, &state) == ERROR_DEVICE_NOT_CONNECTED, "nor has XInput");
    Check(Contains(ds2vr::Respond(live, "pad hold 1000"), "\"ok\": true") && poll(0, &state) == ERROR_SUCCESS &&
          state.Gamepad.wButtons == 0 && state.Gamepad.sThumbLY == 0, "the virtual one is there, and neutral");
    physical(FALSE);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 2, "pass the fixture XInput DLL");
    const auto module = LoadLibraryW(argv[1]);
    Check(module != nullptr, "the fixture XInput DLL loaded");
    const auto poll = reinterpret_cast<decltype(&XInputGetState)>(GetProcAddress(module, "XInputGetState"));
    const auto physical = reinterpret_cast<PadSwitch>(GetProcAddress(module, "FixturePhysical"));
    const auto start = reinterpret_cast<PadSwitch>(GetProcAddress(module, "FixtureStart"));
    Check(poll && physical && start, "the fake pad and its switches exist");

    auto& log = *new ds2vr::Log;
    auto& host = *new ds2vr::Host(log, L"", {}, {});
    auto& camera = *new CameraFixture;
    auto& reloader = *new ds2vr::Reloader(host, {}, [&camera](int enable, std::uintptr_t expected) {
        return camera.Access(enable, expected);
    });
    auto& live = *new ds2vr::Live{host, reloader};

    const auto ask = [&](const std::string& command) { return ds2vr::Respond(live, command); };
    Check(Contains(ask("pad status"), "\"ok\": true"), "the test host starts its status hook");

    XINPUT_STATE state{};
    Check(poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "status did not connect a virtual device");
    Check(Contains(ask("pad status"), "\"polls\": 1"), "polling is visible before the session starts");
    Check(Contains(ask("pad hold 4000"), "\"ok\": true"), "a four-second window holds neutral presence");
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.wButtons == 0 && state.Gamepad.sThumbLY == 0,
          "manual hold publishes a connected neutral state");
    std::this_thread::sleep_for(1100ms);
    Check(poll(0, &state) == ERROR_SUCCESS && state.Gamepad.sThumbLY == 0,
          "the four-second hold remains present after a second without any input");
    Check(Contains(ask("pad cancel"), "\"ok\": true") && poll(0, &state) == ERROR_SUCCESS &&
          poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "cancel publishes neutral before disconnecting");

    // The session's lease, with the commands the mod sends.
    const auto begin = [&](unsigned milliseconds) { return core::LeaseId(ask("pad xr begin " + std::to_string(milliseconds))); };
    const auto lease = begin(5000);
    Check(lease != 0, "the host admits a lease for the session");
    const auto id = std::to_string(lease);
    const auto send = [&](core::PadSticks sticks) { return ask(core::PadRequest(id, {GetTickCount64(), sticks})); };
    const auto read = [&] { return poll(0, &state) == ERROR_SUCCESS; };
    Check(read() && state.Gamepad.sThumbLY == 0, "the lease starts present and neutral");
    Check(Contains(ask("pad a+lt 700"), "\"ok\": false"), "a manual button chord cannot bleed into the lease");

    const core::PadSticks both{{16384, -32768}, {32767, 8192}};
    Wait([&] {
        send(both);
        return read() && state.Gamepad.sThumbLX == 16384 && state.Gamepad.sThumbLY == -32768 &&
               state.Gamepad.sThumbRX == 32767 && state.Gamepad.sThumbRY == 8192;
    }, "both sticks of the lease reach the polled pad");
    Check(state.Gamepad.wButtons == 0 && state.Gamepad.bLeftTrigger == 0 && state.Gamepad.bRightTrigger == 0,
          "a sample of sticks invents no buttons or triggers");
    const auto status = ask("pad xr status");
    Check(Contains(status, "\"ok\": true") && !Contains(status, "\"xr_polls\": 0"), "status saw a poll that received the lease's axes");

    send(both);
    physical(TRUE);
    Check(read() && state.Gamepad.sThumbLX == 15000 && state.Gamepad.sThumbLY == 24000 &&
          state.Gamepad.sThumbRX == 32767 && state.Gamepad.wButtons == XINPUT_GAMEPAD_B &&
          state.Gamepad.bLeftTrigger == 77, "physical input and the free stick of the lease coexist");
    Check(poll(1, &state) == ERROR_SUCCESS && state.Gamepad.sThumbRX == 0, "the lease affects controller zero only");
    physical(FALSE);

    Wait([&] { send(both); return read() && state.Gamepad.sThumbRX == 32767; }, "the lease sticks come back without the physical pad");
    const auto moving_packet = state.dwPacketNumber;
    Wait([&] { return read() && state.Gamepad.sThumbRX == 0; }, "a stalled sender releases the stale stick");
    Check(state.dwPacketNumber != moving_packet, "the game's packet number changes when a stale axis releases");

    // The D-pad is four bits of the buttons: a controller of VR has none, so the session presses them with a stick.
    Wait([&] {
        ask(core::PadRequest(id, {GetTickCount64(), {}, core::PadKeys{core::kPadUp | core::kPadRight, 0, 0}}));
        return read() && state.Gamepad.wButtons == (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT);
    }, "the D-pad of the lease reaches the polled pad");
    Check(state.Gamepad.sThumbLX == 0 && state.Gamepad.sThumbLY == 0, "and moves no stick");

    Check(Contains(ask("pad xr end " + id), "\"ok\": true") && Contains(ask("pad status"), "\"xr\": false"),
          "the session gives its lease back");
    Check(read() && state.Gamepad.sThumbRX == 0 && !state.Gamepad.wButtons && poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED,
          "the end of a lease leaves no active stick or D-pad, then no controller");

    // The last sample may cross the deadline. The host must refuse it, and it must never reconnect the controller.
    Check(begin(100) != 0 && read(), "a short lease starts present");
    std::this_thread::sleep_for(150ms);
    Check(read() && state.Gamepad.sThumbLX == 0, "an expired lease publishes one neutral poll");
    Check(Contains(send(both), "\"expired\": true"), "a sample after the lease ran out is refused as expired");
    Check(poll(0, &state) == ERROR_DEVICE_NOT_CONNECTED, "a late sample never reconnects the controller");
    CheckStart(live, camera, poll, physical, start);
    CheckAlone(live, poll, physical);
    return 0;
}
