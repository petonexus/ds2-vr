#include "loader/live/pad.h"

#include "loader/live/command.h"

#include <Xinput.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <optional>
#include <string_view>

#include "core/pad_lease.h"
#include "core/start_gate.h"

namespace ds2vr {
namespace {

struct Axis {
    std::string_view name;
    SHORT XINPUT_GAMEPAD::* field;
};

constexpr Axis kAxes[] = {
    {"lx", &XINPUT_GAMEPAD::sThumbLX}, {"ly", &XINPUT_GAMEPAD::sThumbLY},
    {"rx", &XINPUT_GAMEPAD::sThumbRX}, {"ry", &XINPUT_GAMEPAD::sThumbRY},
};
static_assert(core::kPadUp == XINPUT_GAMEPAD_DPAD_UP && core::kPadDown == XINPUT_GAMEPAD_DPAD_DOWN &&
              core::kPadLeft == XINPUT_GAMEPAD_DPAD_LEFT && core::kPadRight == XINPUT_GAMEPAD_DPAD_RIGHT &&
              core::kPadStart == XINPUT_GAMEPAD_START && core::kPadBack == XINPUT_GAMEPAD_BACK &&
              core::kPadLeftStick == XINPUT_GAMEPAD_LEFT_THUMB &&
              core::kPadRightStick == XINPUT_GAMEPAD_RIGHT_THUMB && core::kPadLeftShoulder == XINPUT_GAMEPAD_LEFT_SHOULDER &&
              core::kPadRightShoulder == XINPUT_GAMEPAD_RIGHT_SHOULDER && core::kPadA == XINPUT_GAMEPAD_A &&
              core::kPadB == XINPUT_GAMEPAD_B && core::kPadX == XINPUT_GAMEPAD_X && core::kPadY == XINPUT_GAMEPAD_Y);
constexpr unsigned kPulseLimit = 10'000;

struct PadInput {
    XINPUT_GAMEPAD buttons{};
    std::array<std::optional<SHORT>, std::size(kAxes)> axes;

    void Apply(XINPUT_GAMEPAD& gamepad) const {
        gamepad.wButtons |= buttons.wButtons;
        if (buttons.bLeftTrigger) gamepad.bLeftTrigger = 255;
        if (buttons.bRightTrigger) gamepad.bRightTrigger = 255;
        for (std::size_t i = 0; i < axes.size(); ++i) {
            if (axes[i]) gamepad.*kAxes[i].field = *axes[i];
        }
    }
};

struct Polls {
    std::uint64_t count = 0, xr = 0, time = 0;
    bool connected = false;
    XINPUT_GAMEPAD last{};
};

std::atomic<void*> g_original;
std::atomic<bool> g_ignore_real = false;
std::mutex g_lock;
PadInput g_input;
ULONGLONG g_until = 0, g_deadline = 0, g_hold_until = 0;
unsigned g_pending = 0;
DWORD g_packet = 0;
bool g_was_present = false;
core::PadLease g_xr;
Polls g_polls;
Viewpoint* g_viewpoint = nullptr;
core::StartGate g_start;

core::PadSticks Sticks(const XINPUT_GAMEPAD& pad) {
    return {{pad.sThumbLX, pad.sThumbLY}, {pad.sThumbRX, pad.sThumbRY}};
}

void SetSticks(XINPUT_GAMEPAD& pad, core::PadSticks sticks) {
    pad.sThumbLX = sticks.left.x;
    pad.sThumbLY = sticks.left.y;
    pad.sThumbRX = sticks.right.x;
    pad.sThumbRY = sticks.right.y;
}

bool Same(const XINPUT_GAMEPAD& a, const XINPUT_GAMEPAD& b) {
    return a.wButtons == b.wButtons && a.bLeftTrigger == b.bLeftTrigger && a.bRightTrigger == b.bRightTrigger &&
           Sticks(a) == Sticks(b);
}

DWORD WINAPI State(DWORD index, XINPUT_STATE* state) {
    const auto original = reinterpret_cast<decltype(&XInputGetState)>(g_original.load());
    const DWORD result = g_ignore_real ? ERROR_DEVICE_NOT_CONNECTED : original(index, state);
    if (index || !state) return result;
    const std::lock_guard lock(g_lock);
    const auto now = GetTickCount64();
    ++g_polls.count;
    g_polls.time = now;
    const bool started = g_pending && now <= g_deadline;
    if (g_pending) {
        // Start the duration at the first poll. Drop stale input if focus returns much later.
        if (started) g_until = now + g_pending;
        g_pending = 0;
    }
    const bool manual = now < g_until;
    const bool present = manual || now < g_hold_until || g_xr.InUse(now);
    const bool released = !present && g_was_present;
    const bool was_present = g_was_present;
    g_was_present = present;
    if (result != ERROR_SUCCESS) {
        // Publish one successful neutral poll before returning virtual disconnection.
        if (result != ERROR_DEVICE_NOT_CONNECTED || (!present && !released)) {
            g_polls.connected = false;
            g_polls.last = {};
            g_start = {};
            return result;
        }
        *state = {};
    }

    bool keeps_view = false;
    if (manual) g_input.Apply(state->Gamepad);
    else {
        const auto physical = Sticks(state->Gamepad);
        const auto merged = g_xr.Merge(now, physical, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
        const auto keys = g_xr.Keys(now);
        if (merged != physical || keys != core::PadKeys{}) ++g_polls.xr;
        SetSticks(state->Gamepad, merged);
        keeps_view = keys.buttons & core::kPadKeepsView;
        state->Gamepad.wButtons |= static_cast<WORD>(keys.buttons & ~core::kPadKeepsView);
        state->Gamepad.bLeftTrigger = std::max(state->Gamepad.bLeftTrigger, keys.left_trigger);
        state->Gamepad.bRightTrigger = std::max(state->Gamepad.bRightTrigger, keys.right_trigger);
    }
    const bool delivered_start = g_start.Apply(state->Gamepad.wButtons, now, g_viewpoint, keeps_view);
    if (started || released || delivered_start ||
        (present && (!was_present || !g_polls.connected || !Same(state->Gamepad, g_polls.last)))) {
        ++g_packet;
    }
    state->dwPacketNumber += g_packet;
    g_polls.connected = true;
    g_polls.last = state->Gamepad;
    return ERROR_SUCCESS;
}

bool Hook(std::string& why) {
    if (g_original) return true;
    void* target = nullptr;
    for (auto dll : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (auto module = GetModuleHandleW(dll)) target = reinterpret_cast<void*>(GetProcAddress(module, "XInputGetState"));
        if (target) break;
    }
    if (!target) {
        why = "XInput is not loaded";
        return false;
    }
    if (Patch(target, reinterpret_cast<void*>(State), g_original, why)) return true;
    g_original = nullptr;
    return false;
}

template <typename Number>
bool Read(std::string_view text, Number& number) {
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::string Status() {
    const std::lock_guard lock(g_lock);
    std::string why;
    if (!Hook(why)) return Refuse(why);
    const auto now = GetTickCount64();
    const auto sticks = Sticks(g_polls.last);
    return core::Json().Add("ok", true).Add("polls", g_polls.count).Add("xr_polls", g_polls.xr)
        .Add("last_poll", g_polls.time).Add("connected", g_polls.connected)
        .Add("xr", g_xr.InUse(now)).Add("fresh", g_xr.Fresh(now)).Add("held", now < g_hold_until)
        .Add("lx", sticks.left.x).Add("ly", sticks.left.y).Add("rx", sticks.right.x).Add("ry", sticks.right.y)
        .Add("buttons", static_cast<unsigned>(g_polls.last.wButtons)).Add("lt", static_cast<unsigned>(g_polls.last.bLeftTrigger))
        .Add("rt", static_cast<unsigned>(g_polls.last.bRightTrigger)).Text();
}

std::string Xr(const Words& args) {
    if (args.size() == 2 && args[1] == "status") return Status();
    if (args.size() == 3 && args[1] == "begin") {
        std::uint64_t duration = 0;
        if (!Read(args[2], duration) || !duration || duration > core::PadLease::max_duration) {
            return Refuse("use 1 to 120000 ms for the XR session");
        }
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (now < g_until || (g_pending && now <= g_deadline)) return Refuse("wait for the manual pad input to expire");
        std::string why;
        if (!Hook(why)) return Refuse(why);
        const auto id = g_xr.Begin(GetTickCount64(), duration);
        if (!id) return Refuse("an XR session already owns the pad");
        return core::Json().Add("ok", true).Add("id", id).Text();
    }
    std::uint64_t id = 0;
    if (args.size() >= 3 && Read(args[2], id) && id) {
        if (args.size() == 3 && args[1] == "end") {
            const std::lock_guard lock(g_lock);
            if (!g_xr.End(id, GetTickCount64())) return Refuse("no matching active XR session");
            return core::Json().Add("ok", true).Text();
        }
        if ((args.size() == 5 || args.size() == 8 || args.size() == 11) && args[1] == "sample") {
            core::PadSample sample;
            auto& [left, right] = sample.sticks;
            if (!Read(args[3], sample.time) ||
                (args.size() == 5 && args[4] != "neutral") ||
                (args.size() >= 8 && !(Read(args[4], left.x) && Read(args[5], left.y) &&
                                       Read(args[6], right.x) && Read(args[7], right.y))) ||
                (args.size() == 11 && !(Read(args[8], sample.keys.buttons) && Read(args[9], sample.keys.left_trigger) &&
                                        Read(args[10], sample.keys.right_trigger)))) {
                return Refuse("give the sample tick and neutral, or four axes between -32768 and 32767, then buttons and two triggers");
            }
            const std::lock_guard lock(g_lock);
            const auto now = GetTickCount64();
            if (!g_xr.InUse(now)) return core::Json().Add("ok", false).Add("expired", true).Text();
            if (!g_xr.Sample(id, now, sample)) return Refuse("wrong XR session, stale or out-of-order sample");
            return core::Json().Add("ok", true).Text();
        }
    }
    return Refuse("use xr begin <ms>, xr sample <id> <tick> [neutral or lx ly rx ry [buttons lt rt]], xr end <id>, or xr status");
}

#ifndef DS2VR_PLAYER
const Register pad("pad", "<controls> <ms>, cancel, hold <ms>, status, or xr begin/sample/end/status",
                   [](Live&, const Words& args) {
    if (!args.empty() && args[0] == "xr") return Xr(args);
    if (args.size() == 1 && args[0] == "status") return Status();
    if (args.size() == 1 && args[0] == "cancel") {
        const std::lock_guard lock(g_lock);
        g_until = 0;
        g_pending = 0;
        g_hold_until = 0;
        g_xr.Cancel();
        return core::Json().Add("ok", true).Text();
    }
    if (args.size() != 2) return Refuse("give controls and milliseconds, hold and milliseconds, status, or cancel");
    unsigned duration = 0;
    if (!Read(args[1], duration) || !duration || duration > kPulseLimit) return Refuse("use 1 to 10000 ms");
    if (args[0] == "hold") {
        const std::lock_guard lock(g_lock);
        std::string why;
        if (!Hook(why)) return Refuse(why);
        g_hold_until = GetTickCount64() + duration;
        return core::Json().Add("ok", true).Text();
    }
    static const std::map<std::string, int> buttons{
        {"a", XINPUT_GAMEPAD_A}, {"b", XINPUT_GAMEPAD_B}, {"x", XINPUT_GAMEPAD_X}, {"y", XINPUT_GAMEPAD_Y},
        {"lb", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"rb", XINPUT_GAMEPAD_RIGHT_SHOULDER}, {"start", XINPUT_GAMEPAD_START},
        {"back", XINPUT_GAMEPAD_BACK}, {"up", XINPUT_GAMEPAD_DPAD_UP}, {"down", XINPUT_GAMEPAD_DPAD_DOWN},
        {"left", XINPUT_GAMEPAD_DPAD_LEFT}, {"right", XINPUT_GAMEPAD_DPAD_RIGHT},
        {"ls", XINPUT_GAMEPAD_LEFT_THUMB}, {"rs", XINPUT_GAMEPAD_RIGHT_THUMB}};
    PadInput next;
    for (std::size_t at = 0;;) {
        const auto plus = args[0].find('+', at);
        const auto key = args[0].substr(at, plus - at);
        const auto equals = key.find('=');
        if (equals != std::string::npos) {
            const auto name = std::string_view(key).substr(0, equals);
            const auto axis = std::ranges::find(kAxes, name, &Axis::name);
            if (axis == std::end(kAxes)) return Refuse("unknown axis " + std::string(name));
            auto& setting = next.axes[axis - kAxes];
            if (setting) return Refuse("duplicate axis " + std::string(name));
            SHORT value = 0;
            if (!Read(std::string_view(key).substr(equals + 1), value)) {
                return Refuse("use -32768 to 32767 for " + std::string(name));
            }
            setting = value;
        } else if (key == "lt") next.buttons.bLeftTrigger = 255;
        else if (key == "rt") next.buttons.bRightTrigger = 255;
        else if (const auto button = buttons.find(key); button != buttons.end())
            next.buttons.wButtons |= static_cast<WORD>(button->second);
        else return Refuse("unknown button " + key);
        if (plus == std::string::npos) break;
        at = plus + 1;
    }
    const std::lock_guard lock(g_lock);
    if (g_xr.InUse(GetTickCount64())) return Refuse("the XR session owns the pad");
    std::string why;
    if (!Hook(why)) return Refuse(why);
    g_input = next;
    g_until = 0;
    g_pending = duration;
    g_deadline = GetTickCount64() + 1000;
    return core::Json().Add("ok", true).Text();
});
#endif

}  // namespace

#ifdef DS2VR_PLAYER
std::string PlayerInput(Viewpoint& view, std::string_view request) {
    if (request == "viewpoint on") return view.Answer(Viewpoint::Action::On);
    if (request == "viewpoint off") return view.Answer(Viewpoint::Action::Off);
    if (request == "viewpoint status") return view.Answer(Viewpoint::Action::Status);
    if (!request.starts_with("pad xr ") || request.size() > 256) return Refuse("unknown VR input");
    request.remove_prefix(4);
    Words words;
    for (;;) {
        const auto split = request.find(' ');
        if (!split || words.size() >= 11) return Refuse("invalid XR sample");
        words.emplace_back(request.substr(0, split));
        if (split == request.npos) break;
        request.remove_prefix(split + 1);
    }
    return Xr(words);
}
#endif

void EnablePadStartRelease(Viewpoint& view) {
    const std::lock_guard lock(g_lock);
    if (g_viewpoint != &view) {
        g_viewpoint = &view;
        g_start = {};
    }
    std::string why;
    Hook(why);
}

void IgnoreRealPads() { g_ignore_real = true; }

std::uint64_t PadPolls() {
    const std::lock_guard lock(g_lock);
    return g_polls.count;
}

}  // namespace ds2vr
