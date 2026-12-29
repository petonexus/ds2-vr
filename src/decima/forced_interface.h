// The parts of the game's interface that its forced first person covers.
//
// The mod keeps the first person by the game's own switch for it. The game's first-person module reads that switch and asks for
// the interface of a scripted moment (ForcedSubjective), which has no action prompts, no notices, no compass and no markers. In
// the first person that the player asks for with the button, the same module leaves them on. This gives those parts back, and
// nothing else: the game's own menus, scenes and wheels still hide what they hide.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Two globals of the game, and the tables that the objects behind them must have.
struct ForcedTables {
    std::uintptr_t screens, parts;  // the globals
    std::uintptr_t sequence, icons, markers, compass, room_marks;
    std::uintptr_t notices = 0;
};
std::optional<ForcedTables> ResolveForcedTables() noexcept;

// `active` has a bit for each sequence (EDSUISequence) that runs. The lowest one decides what is shown.
bool ForcedCoversIcons(std::uint64_t active) noexcept;  // only the forced view hides the prompts now
bool ForcedCoversMarks(std::uint64_t active) noexcept;  // the same for the markers and the compass
bool ForcedCoversNotices(std::uint64_t active) noexcept;  // the same for the notices at the side

// How the game asks for the prompt of one of its actions, once for each frame that the action is offered. False when it is not
// taken. Reading the action's button does not go through here.
using PromptRequest = bool(void* pads, const void* request, bool tap);
inline constexpr Signature kPromptRequest{
    "DSPadOperator request of a prompt", "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 81 68 50 02 00"};
// The first person offers its zoom like that for as long as it lasts. In the headset it never ends, and the zoom has no lens there.
bool IsZoomPrompt(const void* request) noexcept;

// How the game puts each part as the sequences that run now want it, right after their set changed.
using ApplySequences = void(void* sequence);
inline constexpr Signature kApplySequences{
    "DSUISequenceStateController applies its set",
    "40 53 55 56 57 41 54 41 55 41 56 41 57 48 81 EC F8 01 00 00 48 8B F9 E8 ?? ?? ?? ?? 48 89 84 24 48 02 00 00"};

struct ForcedView {
    bool read = false, forced = false, icons = false, marks = false;  // icons and marks: given back in this frame
    bool notices = false;       // given back, and one of them is up
    bool room = false;          // the player's room shows all that it shows without the forced view
    std::uint16_t prompts = 0;  // the actions that the game has to show now
};

// On the game's thread, right after its first-person module chose the interface: the game writes the same words from there.
class ForcedInterface {
public:
    // The markers are the names over what the sensor found, too. For those `compass` is false: nobody asked where north is.
    ForcedView Follow(const ForcedTables& tables, bool icons, bool marks, bool notices = false, bool compass = true) noexcept;
    // The player's room has a sequence of its own (PrivateRoom, 40), with marks, names and a guide to the buttons that the forced
    // view hides. Lets the game put the parts as if the forced view did not run, which it still does. Call it after Follow.
    bool ShowRoom(const ForcedTables& tables, ApplySequences* apply, bool wanted) noexcept;

private:
    bool lent_icons_ = false, lent_marks_ = false, lent_compass_ = false, lent_notices_ = false, lent_room_ = false, room_hidden_ = false;
    std::uint64_t room_set_ = 0;
};

}  // namespace decima
