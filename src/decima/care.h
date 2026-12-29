// The care action of the pod: its offer, which the game makes only in a first person of its own, how it judges the rocking,
// and what it does to the player's camera while it runs.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Whether the first person offers the care action in this frame, written at the module's +0xF8. The choice of a first person
// that something forces goes past it and leaves a no.
using CareOffer = void(void* module);
inline constexpr Signature kCareOffer{
    "DSSubjectiveCamera care offer",
    "48 89 5C 24 08 57 48 83 EC 20 48 8B 41 18 48 8B F9 48 8B 98 C8 56 00 00 48 8B 83 B0 02 00 00 83"};
bool IsCareOffer(const void* match) noexcept;

struct CareTables {
    std::uintptr_t pad, controller, equipment;          // the tables that the objects must have
    std::uintptr_t pad_kind, other_input, options;      // globals behind the choice between the stick and the motion sensor
    std::uintptr_t parameters, plugin;                  // two more tables: the player's parameters and the action's own plugin
    std::uintptr_t mover = 0, custom_mover = 0;         // records of the two types of mover that hang a thing from a joint
    std::uintptr_t attached = 0;                        // and of the one type of entity that keeps a parent it still waits for
};
std::optional<CareTables> ResolveCareTables() noexcept;

struct CareState {
    unsigned action = 0, words = 0;  // the player's action, and what stands beside the button of the offer
    bool offered = false;            // the button begins the care action now
    bool active = false;             // the care action runs
    bool listed = false, disabled = false;
    bool stick = false;              // the left stick rocks, and not the motion of the controller
    // How far the stick travels in a second, as the game measures it: `least` is a good rock, over `most` it is too hard.
    float pace = 0, least = 0, most = 0;
    // What has to be so before it measures anything: it counts now, and the left stick is `ahead` and not locked.
    bool counts = false, locked = false;
    float ahead = 0;
};
std::optional<CareState> ReadCare(std::uintptr_t player, const CareTables& tables) noexcept;

// The action while it runs. In its first phase the player only looks at the pod: nothing is counted and the button of the end does
// nothing. In the second he holds it, and stage 3 of that is the rocking.
struct CareRun {
    std::uintptr_t plugin = 0;
    unsigned phase = 0, wanted = 0, stage = 0;
    float looked = 0;   // seconds in the first phase
    bool room = false;  // the action of the private room, with a camera of its own
};
std::optional<CareRun> RunningCare(std::uintptr_t player, const CareTables& tables) noexcept;
// The game goes from the first phase to the second when its camera looks down at the pod, which the mod's level view never does.
// Asks for the second phase as the game itself does there. On the game's thread.
bool TakeThePod(std::uintptr_t player, const CareTables& tables) noexcept;
// Asks for the end of the action as the game does when something interrupts it, in either phase. On the game's thread.
bool EndCare(std::uintptr_t player, const CareTables& tables) noexcept;

// The care action asks the camera for a set of its own, with the pod in view, before each choice. Takes that request back, so
// the first person of the walk stays. Only while the action runs.
bool KeepWalkingSet(void* module) noexcept;
// It also turns the camera down to the pod and to where the body faces, and once more to the front as it ends, when the player's
// action is already the walk's (`just_over`). Forgets that turn, before the camera's update.
bool ForgetCareTurn(void* mode, const void* player, bool just_over) noexcept;

}  // namespace decima
