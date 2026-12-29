// Exercise the development command on the host's real frame queue without graphics or a game.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <thread>
#include <utility>

#include "loader/host.h"
#include "loader/live/viewpoint.h"

namespace {

using namespace ds2vr;
using Action = Viewpoint::Action;
using namespace std::chrono_literals;

const live::Host* g_frames = nullptr;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "viewpoint: %s\n", why);
    std::abort();
}

struct Fixture {
    Log log;
    Host host{log, L"", {}, {}};
    std::atomic<std::uintptr_t> service = 42;
    std::atomic<bool> flag = false;
    std::atomic<int> reads = 0, enables = 0, disables = 0;
    std::atomic<bool> fail_disable = false;
    std::atomic<bool> paused = false, quiet = false;
    std::atomic<DWORD> frame_thread = 0;
    std::atomic<bool> focus = false, key = false;
    std::atomic<int> menu = -1;
    Viewpoint view{host, [this](int enable, std::uintptr_t expected) -> std::optional<Viewpoint::Reading> {
        Check(GetCurrentThreadId() == frame_thread, "camera access must run on the frame thread");
        const auto current = service.load();
        if (!current || (expected && current != expected)) return {};
        if (enable >= 0) {
            Check(expected == current, "each write targets the service whose flag was read");
            if (enable) ++enables;
            else {
                ++disables;
                if (fail_disable) return {};
            }
            flag = enable != 0;
        }
        const bool observed = flag;
        ++reads;
        return Viewpoint::Reading{current, observed};
    }, [this] {
        Check(GetCurrentThreadId() == frame_thread, "keyboard and menu sampling stays on the frame thread");
        const int current = menu;
        return Viewpoint::Input{focus, key, current < 0 ? std::nullopt : std::optional(current == 0)};
    }};
    std::jthread pump;

    Fixture() {
        static constexpr live::Mod mod{
            [](const live::Host& host, char*, std::size_t) {
                g_frames = &host;
                return true;
            },
            [] {}, nullptr};
        std::string why;
        Check(host.Change({&mod, nullptr, 1, {}}, why), "start the frame fixture");
        pump = std::jthread([this](std::stop_token stop) {
            frame_thread = GetCurrentThreadId();
            while (!stop.stop_requested()) {
                if (paused) quiet = true;
                else g_frames->frame();
                std::this_thread::sleep_for(1ms);
            }
        });
    }
};

void WaitForRead(Fixture& test) {
    const auto before = test.reads.load();
    const auto deadline = std::chrono::steady_clock::now() + 800ms;
    while (test.reads <= before && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(1ms);
    Check(test.reads > before, "observe a fresh camera read");
}

void Ownership() {
    Fixture test;
    const auto idle = test.view.Request(Action::Status);
    Check(idle.ok && idle.flag == false && !idle.owned && test.enables == 0, "start with no owned camera");
    test.flag = true;
    const auto occupied = test.view.Request(Action::Toggle);
    Check(!occupied.ok && occupied.flag == true && !occupied.owned && test.enables == 0, "refuse somebody else's flag");
    Check(test.view.Request(Action::Off).ok && test.flag && test.disables == 0, "do not clear somebody else's flag");
    test.flag = false;
    const auto on = test.view.Request(Action::On);
    Check(on.ok && on.flag == true && on.owned && test.enables == 1, "claim and read back the native flag");
    WaitForRead(test);
    Check(test.view.Request(Action::On).ok && test.enables == 1, "repeated enable is idempotent");
    test.flag = false;
    WaitForRead(test);
    test.flag = true;  // The game has re-enabled it on its own.
    const auto lost = test.view.Request(Action::Status);
    Check(lost.ok && lost.flag == true && !lost.owned && lost.lost, "observe and respect the game's cancellation");
    Check(test.view.Request(Action::Off).ok && test.flag && test.disables == 0, "do not clear a flag enabled after losing ownership");
    test.flag = false;
    Check(test.view.Request(Action::Toggle).owned, "toggle can opt in again explicitly");
    test.service = 73;  // A replacement service owns the on flag.
    const auto replaced = test.view.Request(Action::Off);
    Check(replaced.ok && replaced.flag == true && !replaced.owned && test.disables == 0,
          "do not write to a replacement service");
}

void Lifecycle() {
    Fixture test;
    std::string why;
    Check(test.view.Request(Action::On).owned, "opt in before reload");
    test.fail_disable = true;
    Check(!test.view.BeforeReload(why) && test.flag && !why.empty(), "refuse a reload with unconfirmed restoration");
    test.view.AfterReload();
    test.fail_disable = false;
    Check(test.view.BeforeReload(why) && !test.flag, "restore the flag before allowing a reload");
    Check(!test.view.Request(Action::On).ok && test.enables == 1, "block writes across the reload");
    test.view.AfterReload();
    Check(test.view.Request(Action::On).owned, "only a new opt-in can own the camera after a reload");

    // A version that died of a fault: no frame comes until the next one, whose first frame gives the camera back.
    const int given_back = test.disables;
    Check(test.host.TurnOff(why), "turn the mod off as after a fault");
    test.quiet = false;
    test.paused = true;
    while (!test.quiet) std::this_thread::sleep_for(1ms);
    const auto asked = std::chrono::steady_clock::now();
    Check(test.view.BeforeReload(why) && test.flag && std::chrono::steady_clock::now() - asked < 500ms,
          "the next version is let in without waiting for a frame that cannot come");
    test.paused = false;
    WaitForRead(test);
    test.view.AfterReload();
    const auto released = test.view.Request(Action::Status);
    Check(released.ok && !released.owned && !test.flag && test.disables == given_back + 1, "the first frame gives the camera back");
    Check(test.view.Request(Action::On).owned, "and it can be taken again");
    test.quiet = false;

    test.paused = true;
    const auto pause_deadline = std::chrono::steady_clock::now() + 800ms;
    while (!test.quiet && std::chrono::steady_clock::now() < pause_deadline)
        std::this_thread::sleep_for(1ms);
    Check(test.quiet, "pause the frame thread before timing the request");
    const auto deadline = std::chrono::steady_clock::now() + 1900ms;
    const auto stalled = test.view.Request(Action::End);
    Check(!stalled.ok && std::chrono::steady_clock::now() < deadline, "end is bounded without frames");
    test.paused = false;
    const auto closed = test.view.Request(Action::End);
    Check(closed.ok && closed.flag == false && !closed.owned, "end restores the camera on a resumed frame");
    Check(!test.view.Request(Action::Toggle).ok && !test.flag, "no further opt-in after session close");
}

// Wait for an observer to finish after the test inputs changed, then query on a frame.
void Poll(Fixture& test, bool expected, const char* why) {
    const auto next = test.host.Now().frames + 2;
    const auto deadline = std::chrono::steady_clock::now() + 800ms;
    while (test.host.Now().frames < next && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(1ms);
    Check(test.host.Now().frames >= next, "advance the frame observer");
    const auto status = test.view.Request(Action::Status);
    Check(status.ok && status.owned == expected, why);
}

void Hotkey() {
    Fixture test;
    std::string why;
    Check(!test.view.Request(Action::Arm).ok, "refuse arming without a current menu reading");
    test.menu = 1;
    Check(!test.view.Request(Action::Arm).ok, "refuse arming in a menu");
    test.menu = 0;
    test.focus = true;
    test.key = true;
    Poll(test, false, "F9 alone cannot activate an unarmed session");
    const auto armed = test.view.Request(Action::Arm);
    Check(armed.ok && armed.armed && armed.menu_clear == true, "arm F9 in exploration");
    Poll(test, false, "arming with F9 down does not activate");
    test.key = false;
    Poll(test, false, "release F9 before opting in");
    test.key = true;
    Poll(test, true, "enable on a new F9 press");
    Poll(test, true, "holding F9 does not repeat");
    test.menu = 1;
    Poll(test, false, "release an owned camera when a menu opens");
    test.menu = 0;
    Poll(test, false, "a key held across a menu does not enable");
    test.key = false;
    Poll(test, false, "return to neutral input");
    test.focus = false;
    test.key = true;
    Poll(test, false, "F9 outside the game is ignored");
    test.focus = true;
    Poll(test, false, "a key held while changing focus does not enable");
    test.key = false;
    Poll(test, false, "release after changing focus");
    test.key = true;
    Poll(test, true, "a fresh focused edge resumes deliberate activation");
    test.key = false;
    Poll(test, true, "keep playing while the key is up");
    test.key = true;
    Poll(test, false, "F9 releases on the next edge");
    test.key = false;
    Poll(test, false, "release after the second toggle");
    test.key = true;
    Poll(test, true, "the opt-in lasts across successive toggles");
    Check(test.view.BeforeReload(why) && !test.flag, "reload releases the camera");
    test.view.AfterReload();
    Poll(test, false, "held key cannot re-enable after reload");
    test.key = false;
    Poll(test, false, "release after reload");
    test.key = true;
    Poll(test, false, "reload revokes the opt-in even for a fresh key");

    test.key = false;
    Check(test.view.Request(Action::Arm).armed, "arm again after reload");
    Poll(test, false, "wait for a new press after rearming");
    test.key = true;
    Poll(test, true, "the fresh opt-in works");
    test.menu = -1;
    Poll(test, false, "an unavailable controller releases an owned camera");
    test.menu = 0;
    Poll(test, false, "a key held through an unavailable controller does not enable");
    test.key = false;
    Poll(test, false, "wait for F9 to return to neutral");
    test.key = true;
    Poll(test, true, "a new press works after the controller returns");
    const auto disarmed = test.view.Request(Action::Disarm);
    Check(disarmed.ok && !disarmed.armed && !disarmed.owned && !test.flag, "disarm stops F9 and releases the camera");
}

}  // namespace

int main() {
    Ownership();
    Lifecycle();
    Hotkey();
}
