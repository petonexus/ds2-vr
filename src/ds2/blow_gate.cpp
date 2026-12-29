#include "ds2/blow_gate.h"

#include <atomic>

#include "core/blow_button.h"
#include "decima/prompt_icon.h"
#include "ds2/player_fit.h"

namespace ds2 {
namespace {

core::BlowButton g_button;
std::atomic<std::uint64_t> g_blocked = 0, g_free = 0;
std::atomic<std::uint64_t> g_restricted = 0, g_chosen = 0, g_unreadable = 0, g_filtered = 0;
std::atomic<int> g_last = -1;

}  // namespace

void ToldOfBlow(std::uint64_t now) { g_button.Tell(now); }

void ForgetBlows() {
    g_button.Forget();
    g_blocked = 0;
    g_free = 0;
    g_restricted = 0;
    g_chosen = 0;
    g_unreadable = 0;
    g_filtered = 0;
    g_last = -1;
}

void NoteEscapeChoice(BlowPermission permission, bool chosen, std::optional<std::uint8_t> move, bool filtered) {
    if (permission == BlowPermission::Escape) ++g_restricted;
    if (!chosen) return;
    ++g_chosen;
    if (!move) ++g_unreadable;
    if (filtered) ++g_filtered;
    g_last = move ? static_cast<int>(*move) : -1;
}

EscapeChoices ReadEscapeChoices() {
    return {g_restricted.load(), g_chosen.load(), g_unreadable.load(), g_filtered.load(), g_last.load()};
}

bool ButtonStrikes(std::uint64_t now, bool clung) { return g_button.May(now, PlayerFit().On(core::FitKey::PunchOnB), clung); }

BlowPermission TryBlow(std::uint64_t now, bool clung) {
    if (clung) ++g_free;
    if (ButtonStrikes(now)) return BlowPermission::Any;
    if (clung) return BlowPermission::Escape;
    ++g_blocked;
    return BlowPermission::Block;
}

// Calls to the local fighting plugin, not a count of physical button presses.
std::uint64_t BlowsBlocked() { return g_blocked.load(); }
std::uint64_t BlowsToFree() { return g_free.load(); }

bool OffersBlow(bool offered, int function, bool frees, std::uint64_t now) {
    using Button = decima::PromptFunction;
    if (!offered || frees) return offered;
    // Its slot 34 asks about Action too. This is never called for other plugins that use Action.
    if (function != static_cast<int>(Button::Melee) && function != static_cast<int>(Button::Action)) return offered;
    return ButtonStrikes(now);
}

}  // namespace ds2
