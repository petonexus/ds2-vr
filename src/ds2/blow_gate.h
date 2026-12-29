// Right B and the game's own blows, see core/blow_button.h. Decline at the fighting plugin only.
// The pad still carries the button for cancel, the magazine and breaking free.
#pragma once

#include <cstdint>
#include <optional>

namespace ds2 {

void ToldOfBlow(std::uint64_t now);  // the mod holds the button itself, for a fist or the swing of a box
void ForgetBlows();
// Whether the game may begin a blow for the button now.
bool ButtonStrikes(std::uint64_t now, bool clung = false);
enum class BlowPermission { Block, Escape, Any };
BlowPermission TryBlow(std::uint64_t now, bool clung);
std::uint64_t BlowsBlocked();
std::uint64_t BlowsToFree();
// The native choice before the final filter. No button press can be inferred from a try.
struct EscapeChoices {
    std::uint64_t restricted, chosen, unreadable, filtered;
    int last;
};
void NoteEscapeChoice(BlowPermission permission, bool chosen, std::optional<std::uint8_t> move, bool filtered);
EscapeChoices ReadEscapeChoices();
// What the fighting plugin has said to whether it offers something on that function of the pad, and what it is to say: no blow where the
// button does not strike. `frees`: the offer is to break free, independent of the blow setting.
bool OffersBlow(bool offered, int function, bool frees, std::uint64_t now);

}  // namespace ds2
