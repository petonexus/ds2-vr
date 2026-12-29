#include "ds2/rumble.h"

#include <windows.h>
#include <Xinput.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>

#include "core/json.h"
#include "ds2/gamepad.h"

namespace ds2 {
namespace {

// While anything vibrates the game's sound engine repeats itself with every block of sound, a hundred times a second.
constexpr std::uint64_t kQuietMs = 150;

struct Asked {
    std::uint64_t calls = 0, moving = 0;  // all of them, and those with a motor on
    std::uint64_t at = 0;
    core::Motors now;
    core::Motors kick, peak;  // the strongest since the session took it, and since `rumble`
};

std::mutex g_lock;
Asked g_asked;
std::atomic<bool> g_tried = false, g_following = false;

DWORD OnMotors(live::Original<DWORD(DWORD, XINPUT_VIBRATION*)>& original, DWORD index, XINPUT_VIBRATION* vibration) {
    if (index == 0 && vibration) {
        const core::Motors motors{vibration->wLeftMotorSpeed / 65535.0f, vibration->wRightMotorSpeed / 65535.0f};
        const std::lock_guard lock(g_lock);
        ++g_asked.calls;
        if (motors != core::Motors{}) ++g_asked.moving;
        g_asked.at = GetTickCount64();
        g_asked.now = motors;
        g_asked.kick = core::Stronger(g_asked.kick, motors);
        g_asked.peak = core::Stronger(g_asked.peak, motors);
    }
    return original(index, vibration);
}

}  // namespace

void FollowMotors(const live::Host& host) {
    if (g_tried) return;
    // The names the game tries, in its order.
    for (const auto* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        const HMODULE module = GetModuleHandleW(name);
        void* place = module ? reinterpret_cast<void*>(GetProcAddress(module, "XInputSetState")) : nullptr;
        if (!place) continue;
        g_tried = true;
        g_following = live::Hook<OnMotors>::Set(host, place);
        return;
    }
}

core::Motors TakeMotors(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    if (now - std::min(now, g_asked.at) >= kQuietMs) g_asked.now = g_asked.kick = {};
    return core::Stronger(g_asked.now, std::exchange(g_asked.kick, {}));
}

bool RumbleCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "rumble") return false;
    const std::lock_guard lock(g_lock);
    const auto peak = std::exchange(g_asked.peak, {});
    const auto gamepad = ReportGamepad();
    std::snprintf(answer, size, "%s", core::Json().Add("ok", g_following.load()).Add("calls", g_asked.calls).Add("moving", g_asked.moving)
        .Add("left", peak.left).Add("right", peak.right).Add("left_felt", core::Felt(peak.left))
        .Add("right_felt", core::Felt(peak.right)).Add("held", gamepad.held).Add("last_device", gamepad.last).Text().c_str());
    return true;
}

void StopRumble() {
    g_tried = g_following = false;
    const std::lock_guard lock(g_lock);
    g_asked = {};
}

}  // namespace ds2
