// What the game may offer on right B in first person: a blow with the setting or for a fist, and at any time to break free.
#include "ds2/blow_gate.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "core/live.h"
#include "decima/clung.h"
#include "decima/prompt_icon.h"
#include "ds2/fist_contact.h"
#include "ds2/player_fit.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "blow gate: %s\n", why);
    std::exit(1);
}

constexpr int kMelee = static_cast<int>(decima::PromptFunction::Melee), kReload = static_cast<int>(decima::PromptFunction::Reload);

}  // namespace

int main() {
    using ds2::BlowPermission;
    constexpr std::uint64_t kNow = 50'000;
    core::Fit fit;
    ds2::SetPlayerFit(fit);
    Check(!ds2::ButtonStrikes(kNow), "from the factory only the gesture strikes");
    Check(!ds2::OffersBlow(true, kMelee, false, kNow), "so no blow is offered on the button");
    Check(ds2::OffersBlow(true, kReload, false, kNow) && !ds2::OffersBlow(false, kReload, false, kNow), "what else is on it stays as the game says");
    Check(!ds2::OffersBlow(false, kMelee, true, kNow) && !ds2::ButtonStrikes(kNow), "nothing has hold of him, and nothing is let through");
    const int action = static_cast<int>(decima::PromptFunction::Action);
    for (unsigned i = 0; i < 32; ++i) {
        const auto at = kNow + i * 210;
        Check(ds2::OffersBlow(true, kMelee, true, at), "the shake-off prompt remains available");
        Check(!ds2::OffersBlow(true, action, false, at) && !ds2::OffersBlow(true, kMelee, false, at), "neither fighting offer leaks through");
        Check(ds2::TryBlow(at + 1, false) == BlowPermission::Block, "a repeated offer after dismounting never opens the ordinary combo");
    }
    Check(ds2::BlowsBlocked() == 32 && ds2::BlowsToFree() == 0, "the gate can be inspected independently of the pad");
    Check(ds2::TryBlow(kNow + 7100, true) == BlowPermission::Escape && ds2::BlowsToFree() == 1, "B still frees him from a live hold");
    Check(ds2::TryBlow(kNow + 7100, false) == BlowPermission::Block, "no other blow once free, even during the same tick");
    Check(decima::EscapeMove(0x13, false, true) && !decima::EscapeMove(1, false, true) && !decima::EscapeMove(4, false, true),
          "the creature hold admits only its own escape, including when the native gate could choose a different move");
    Check(!decima::EscapeMove(0x13, false, false) && !decima::EscapeMove(0x13, true, false) && decima::EscapeMove(4, true, false),
          "the other hold and an old offer cannot authorize the creature escape");

    ds2::ToldOfBlow(kNow + 8000);
    Check(ds2::ButtonStrikes(kNow + 8100) && ds2::OffersBlow(true, kMelee, false, kNow + 8100), "the mod's own press for a fist begins its blow");
    ds2::ForgetBlows();
    Check(!ds2::ButtonStrikes(kNow + 8100), "and not after the mod has stopped");
    ds2::NoteEscapeChoice(BlowPermission::Escape, false, {}, true);
    const auto none = ds2::ReadEscapeChoices();
    Check(none.restricted == 1 && !none.chosen && !none.filtered && none.last == -1, "no choice is not a rejected move");
    ds2::NoteEscapeChoice(BlowPermission::Escape, true, {}, true);
    ds2::NoteEscapeChoice(BlowPermission::Escape, true, std::uint8_t{1}, true);
    ds2::NoteEscapeChoice(BlowPermission::Escape, false, {}, true);
    const auto denied = ds2::ReadEscapeChoices();
    Check(denied.restricted == 4 && denied.chosen == 2 && denied.unreadable == 1 && denied.filtered == 2 && denied.last == 1,
          "keep the last requested move, even one refused while held");
    ds2::NoteEscapeChoice(BlowPermission::Any, true, std::uint8_t{4}, false);
    const auto allowed = ds2::ReadEscapeChoices();
    Check(allowed.restricted == 4 && allowed.chosen == 3 && allowed.filtered == 2 && allowed.last == 4, "the positive control is unrestricted");
    ds2::ForgetBlows();
    Check(ds2::ReadEscapeChoices().chosen == 0 && ds2::ReadEscapeChoices().last == -1, "no stale choice after the mod stops");

    // By the headset's own words. A punch alone lets none of his presses through: it may have had its blow with no button.
    live::Host host{};
    host.log = [](const char*) {};
    for (const char* told : {"fists right", "fists left", "fists left crate", "fists"}) {
        char answer[512] = "";
        Check(ds2::FistCommand(host, told, answer, sizeof answer) && !ds2::ButtonStrikes(GetTickCount64()), "a punch is no press of the button");
        Check(ds2::FistCommand(host, "fists button", answer, sizeof answer) && ds2::ButtonStrikes(GetTickCount64()), "and the mod's own press is one");
        ds2::StopFists();
    }

    fit.Set(core::FitKey::PunchOnB, 1);
    ds2::SetPlayerFit(fit);
    Check(ds2::ButtonStrikes(kNow + 9000) && ds2::OffersBlow(true, kMelee, false, kNow + 9000), "with the setting the button strikes as it did");
}
