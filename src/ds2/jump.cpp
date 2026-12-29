#include "ds2/jump.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>

#include "core/json.h"
#include "decima/camera_look.h"
#include "decima/jump_gate.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

std::atomic<bool> g_tried = false, g_observing = false;
std::mutex g_lock;
struct Choice {
    std::uint64_t count = 0, tick = 0;
    std::uint8_t request = 0;
    std::uint16_t state = 0;
};
Choice g_choice;

// A native choice after the consumer has succeeded. Movement is measured independently.
bool Chosen(live::Original<decima::ChooseJump>& original, void* plugin) {
    const auto now = GetTickCount64();
    const auto* player = Steered(now) ? PlayerEntity() : nullptr;
    const auto request = decima::LocalJumpRequest(plugin, player);
    const bool accepted = original(plugin);
    if (accepted && request && *request && player == PlayerEntity() && Steered(GetTickCount64())) {
        if (const auto state = decima::LocalJumpChoice(plugin, player)) {
            const std::lock_guard lock(g_lock);
            g_choice = {g_choice.count + 1, now, *request, *state};
        }
    }
    return accepted;
}

// The jump plugin's own gate, asked with the action and 1 in DL; its one caller reads only AL back and keeps nothing across
// the call, so the gate itself is hooked. Its flags are the player's on foot here: the only player whose camera the mod
// steers is the one it runs the gate for, so the gate is asked with the flag down only while that steering is live.
using JumpGate = bool(void*, char);

bool Blocked(live::Original<JumpGate>& original, void* action, char skip) {
    const decima::LookingAroundAside aside(Steered(GetTickCount64()) ? decima::FlagsOfAction(action) : nullptr);
    return original(action, skip);
}

}  // namespace

void StartJump(const live::Host& host) {
    if (g_tried.exchange(true)) return;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    auto* consumer = Find(host, decima::kChooseJump);
    g_observing = base && reinterpret_cast<std::uintptr_t>(consumer) == base + decima::kChooseJumpRva &&
        live::Hook<Chosen>::Set(host, consumer);
    auto* place = Find(host, decima::kJumpBlocked);
    if (place && live::Hook<Blocked>::Set(host, place)) return;
    const auto line = "jump: the game's own first person goes on refusing the jump: " + std::string(decima::kJumpBlocked.name);
    host.log(line.c_str());
}

// After the host removes the hooks it can restart this same DLL if a replacement fails.
void StopJump() {
    g_observing = g_tried = false;
    const std::lock_guard lock(g_lock);
    g_choice = {};
}

std::string JumpObservation() {
    const std::lock_guard lock(g_lock);
    return core::Json().Add("ok", g_observing.load()).Add("count", g_choice.count).Add("tick", g_choice.tick)
        .Add("request", g_choice.request).Add("state", g_choice.state).Text();
}

}  // namespace ds2
