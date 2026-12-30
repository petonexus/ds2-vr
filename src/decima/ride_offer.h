#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace decima {

struct RideTables {
    std::uintptr_t pad, controller, plugin, location = 0, elude = 0, step_on = 0;
};

enum class RideAction { None, Unavailable, Disabled, Board, Truck, Motorcycle, Terminal, TerminalTap, Construction, ConstructionTap, LadderTap };

struct CargoFitDenial {
    std::uintptr_t owner;
    std::uint32_t ticket;
    std::uint64_t target;
    bool operator==(const CargoFitDenial&) const = default;
};

struct RideOffer {
    RideAction action = RideAction::None;
    std::uint32_t ticket = 0;
    std::uint64_t target = 0;
    std::optional<unsigned> disabled_reason = {};
    std::optional<CargoFitDenial> cargo_denial = {};
    bool operator==(const RideOffer&) const = default;
};

std::optional<RideTables> ResolveRideTables() noexcept;
RideOffer ReadRideOffer(std::uintptr_t player, const RideTables& tables) noexcept;

// The edge that a tap of the action button would climb onto now, as the plugin that offers it keeps it.
struct StepUp {
    std::array<double, 3> edge;  // in the world
    core::Vec3 out;              // level and one long, away from the wall towards the player
};
std::optional<StepUp> ReadStepUp(std::uintptr_t player, const RideTables& tables) noexcept;
// The edge before a player whose weapon alone keeps the game from offering that climb. It comes from the sensor that the offer
// is made of, so it says where the edge is and not that a tap would climb it.
std::optional<StepUp> ReadBarredStepUp(std::uintptr_t player, const RideTables& tables) noexcept;

// Taking the parked vehicle beside him apart, which the game offers under a held Start: whether it lets this one go, which it does
// not with cargo on it, and how much of the hold it has counted, 0 to 1.
struct TakeApart {
    bool allowed = false;
    float share = 0;
};
std::optional<TakeApart> ReadTakeApart(std::uintptr_t player, const RideTables& tables) noexcept;

// The piece on the ground that the button of Vehicle_Pickup would take now, for a rider of the motorcycle or the board.
struct RidePickup {
    std::uint32_t ticket;
    bool refused;    // the game shows the button crossed out, as when nothing has room for the piece
    core::Vec3 at;   // of the piece, in the world, as the game keeps it for the arm that reaches there
};
std::optional<RidePickup> ReadRidePickup(std::uintptr_t player, const RideTables& tables) noexcept;

// The current pad's published input records, independent of any interpretation of the owner or key.
struct SelectedInput {
    unsigned function, key, ticket;
    bool hold, tap, disabled;
    std::uintptr_t owner_table;
    bool own = false;           // its owner names this player, this controller and this pad as its own
    std::uintptr_t target = 0;  // of a place to use, the place
};
// The input functions that are looked at, and the button that the game's own profile gives each on a gamepad, by its device code
// (seen in the running game, S023/001-padcommands): 112 the crouch, 115 Y, 116 X, 117 A, 118 B, 123 Start, 0 none.
struct InputFunction {
    unsigned function, button;
};
inline constexpr std::array<InputFunction, 17> kInputFunctions{{
    // Get on or off, and mark; interact; the breath; the two of the floating carrier; taking a vehicle apart.
    {168, 116}, {191, 116}, {192, 116}, {195, 112}, {242, 118}, {243, 117}, {158, 123},
    // Collect, like, refill water, hand over; the board, repair and the marker on a zipline; pick up on a ride.
    {179, 115}, {167, 0}, {331, 115}, {181, 115}, {190, 118}, {193, 118}, {332, 118}, {247, 115},
    // Pick up cargo and the backpack: what else the button of collecting could do.
    {178, 115}, {180, 115},
}};
struct MechanicsOffers {
    std::array<std::optional<SelectedInput>, kInputFunctions.size()> selected;  // in the order of kInputFunctions
    unsigned action;
    bool whole = true;  // false when one after the first seven changed under the look: it is left out here
    std::uintptr_t pad = 0, controller = 0;  // the player's own, whose types this look has checked
    bool shared_y = false;  // a change of firing mode or building angle could take the same short press
};
// What the pad has selected for one input function under the current page. `steady` turns false when that changed under the look.
std::optional<SelectedInput> ReadInput(std::uintptr_t player, std::uintptr_t pad, std::uintptr_t controller, unsigned function,
                                       bool& steady) noexcept;
std::optional<MechanicsOffers> ReadMechanicsOffers(std::uintptr_t player, const RideTables& tables) noexcept;
// Whether a short press of Y would collect something now, on foot, and could do nothing else.
bool OnlyCollects(const MechanicsOffers& offers) noexcept;
// The current short Y belongs only to this piece beside a rider.
bool OnlyRidePickup(const MechanicsOffers& offers, const RidePickup& piece) noexcept;

// Whether the controller's current page has this button, and, with a page, whether a record was published under it.
bool ButtonListed(std::uintptr_t controller, unsigned function, std::optional<unsigned> published_page = {}) noexcept;

}  // namespace decima
