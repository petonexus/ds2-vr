// The development commands that carry one tracked sample. `id` is the lease that the matching begin command returned.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/grip_sample.h"
#include "core/hand_magazine.h"
#include "core/head_sample.h"
#include "core/ladder_hold.h"
#include "core/ledge_pull.h"
#include "core/pad_lease.h"
#include "core/reload_motion.h"
#include "core/rope_climb.h"
#include "core/support_grip.h"

namespace core {

// A restored first-person camera can need one more frame at 24–30 fps.
// The consumer must already have seen it advance within the ordinary check.
inline constexpr std::uint64_t kLensCheckMs = 100;
inline constexpr std::uint64_t kFirstCameraCheckMs = kLensCheckMs + 50;

std::string PadRequest(const std::string& id, const PadSample& sample);
std::string HeadRequest(const std::string& id, const HeadSample& sample);
std::string ArmsRequest(const std::string& id, const GripSample& sample);

// The lease id in a begin command's reply, or zero when it was refused.
std::uint64_t LeaseId(const std::string& reply);
// Which hands, left and right, the game's reply to an arms sample says are near a free piece of cargo.
std::array<bool, 2> CargoNear(std::string_view reply);
// Which hands' triggers would take a loose piece beside the player, wherever the hand is. The game does not guard with them then.
std::array<bool, 2> CargoOffered(std::string_view reply);
// Whether the reply to an arms sample says that the player has a weapon out; nothing when it says neither.
std::optional<bool> Armed(std::string_view reply);
// Whether it says that the left hand holds the gun, so the game's aim comes up; nothing when it says neither.
std::optional<bool> Aiming(std::string_view reply);
// Whether the player is riding. A missing or stale action does not authorize steering or the two-strap gesture.
std::optional<bool> InVehicle(std::string_view reply);
// Only an accepted ride report that positively identifies a wheeled vehicle.
bool WheeledRide(std::string_view reply);
// Only an accepted report of the board.
bool BoardRide(std::string_view reply);
// The floating carrier uses the walking controls and camera, even while ridden.
bool CarrierRide(std::string_view reply);
// A bike and an older report of an unspecified wheeled vehicle do not have a cab lever.
bool TruckRide(std::string_view reply);
std::optional<Vec3> TruckHandle(std::string_view reply);
bool MotorcycleRide(std::string_view reply);
// Where the hands of the motorcycle's rider have the handlebar, left and right, from the neutral eyes. A hand without a place is
// one that has something else in it. Nothing at all when the reply does not say.
using BarPlaces = std::array<std::optional<Vec3>, 2>;
std::optional<BarPlaces> Handlebar(std::string_view reply);
// Only the current ladder action, without a weapon or cargo in the hands.
bool LadderActive(std::string_view reply);
// Where that ladder is before the hands, in the frame of the grips. Only while the game has the player on it.
std::optional<LadderSpot> LadderAt(std::string_view reply);
// Up there the game has just found no way off, and has only its jump to offer.
bool LadderRefused(std::string_view reply);
// A missing action cannot transfer the zipline's choice buttons back to an on-foot gesture.
std::optional<bool> ZiplineActive(std::string_view reply);
// The game's own on-foot warning from the current hands sample.
bool BalanceWarning(std::string_view reply);
// Something holds the player, and the game asks for its button over and over (decima/clung.h).
bool Clung(std::string_view reply);
enum class HandUse { Unknown, Free, Cargo, Strap, Busy };
std::array<HandUse, 2> HandUses(std::string_view reply);
struct CargoHold {
    std::size_t side = 0;
    std::uint64_t piece = 0;
    bool operator==(const CargoHold&) const = default;
};
// The other hand has to be free, or only shield (`shielding`): that one lets go of its trigger for the blow.
std::optional<CargoHold> StrikeCargo(std::string_view reply, std::array<bool, 2> shielding = {});
bool BackpackOn(std::string_view reply);
std::optional<std::size_t> BalanceCorrection(std::string_view reply);
// How far the load pulls him over on foot, from -1 to 1 and positive to the right. Nothing while he stands well.
std::optional<float> BalanceLean(std::string_view reply);
struct WaterLevels {
    std::optional<unsigned> stamina, breath;

    bool FellFrom(const WaterLevels& last) const {
        return (stamina && last.stamina && *stamina < *last.stamina) ||
               (breath && last.breath && *breath < *last.breath);
    }
};
WaterLevels WaterEffort(std::string_view reply);
bool RopeActive(std::string_view reply);
bool RopeVertical(std::string_view reply);
std::optional<RopeSpot> RopePlace(std::string_view reply);  // only while attached
std::optional<Ledge> LedgeBefore(std::string_view reply);  // the edge that the game would climb onto, or climbs now
// Both grips must still be free to take the straps on the sample that would press the triggers.
// The hands that the game has at a strap, or is about to: it marks a hand that tries to guard some frames before.
std::array<bool, 2> AtStraps(std::string_view reply);
bool StrapsClear(std::string_view reply);
// Only a fresh on-foot report with empty hands permits the melee gesture.
bool BareHands(std::string_view reply);
// The hands whose trigger raised arms may hold: on foot, unarmed, free or on a strap, and not beside a piece that the trigger
// would take. `held` are those that do so already: the game then reads their guard as busy, and a hand out of sight as unknown.
std::array<bool, 2> ShieldHands(std::string_view reply, std::array<bool, 2> held);
bool FistHands(std::string_view reply);  // bare, or a finger on a strap: no cargo, weapon or ride
// A hit that he took holds the unarmed player, on foot and with nothing in his hands. The game calls them busy meanwhile.
bool Hurt(std::string_view reply);
// A fresh, on-foot firearm in the tracked right hand. The game, not a button, confirms the sight.
struct Firearm {
    std::uint16_t id;
    bool sight;
    bool charging = false;  // it gathers a charge while the trigger is held
};
struct BuildEquipment {
    std::uint16_t id;
    bool ready, changed, hand_projected = false;
    std::uint16_t angle_project = 0;
    bool accepts = false;  // the game would build where the hand points
    std::optional<bool> long_ladder{};  // which of its two lengths the preview shows; nothing for the other tools
};
std::optional<BuildEquipment> BuildTool(std::string_view reply);
std::optional<Firearm> ReadyFirearm(std::string_view reply);
std::optional<std::uint16_t> ReadyGrenade(std::string_view reply);
// Where the left hand holds the gun that is out. Nothing while the reply names none that is ready.
std::optional<GunShape> GunShapeOf(std::string_view reply);
std::optional<bool> SprayOut(std::string_view reply);  // the coating spray is in his hand: on himself, or ahead. Nothing for anything else
bool GrenadeChanged(std::string_view reply);
bool GrenadeAway(std::string_view reply);  // the boomerang flies: the weapon is out, and nothing is in the hand to aim or to throw
bool GrenadeBack(std::string_view reply);  // for a moment, once it is back
bool GrenadesSpent(std::string_view reply);  // the game still has the last hand grenade out, and nothing is in the hand
// A known on-foot firearm the tracked right hand cannot yet fire.
std::optional<std::uint16_t> UnreadyFirearm(std::string_view reply);
// Only a fore-end stroke may reload an aimed long gun while the support is still attached.
bool ReloadHandBusy(std::string_view reply);
std::optional<ReloadTarget> AimedFirearm(std::string_view reply, bool allow_support = false);
// Whether the gun in the hand waits for a magazine by hand. Nothing while the reply names a gun that is not ready to say.
std::optional<bool> HandFed(std::string_view reply);
// Where the gun's own magazine is while the player reloads by hand, and whether the hip has another one. Nothing for a gun that
// keeps the reload of the game.
struct OwnMagazine {
    MagazinePlace place;
    bool spare;
    bool drawn = false;  // the game has none to show, so the mod draws it
    bool operator==(const OwnMagazine&) const = default;
};
std::optional<OwnMagazine> OwnMagazineOf(std::string_view reply);
// Whether the gun is a revolver. It has no magazine to show, so the game's own reload opens it, empties it and loads the set.
bool LoadsADrum(std::string_view reply);
// Whether the game's own reload lets a magazine of this gun fall, so that none has to be drawn.
bool DropsItsOwn(std::string_view reply);
// Whether the game's reply to a head sample says that the player is crouched, or nothing when it does not say.
std::optional<bool> Crouched(std::string_view reply);

}  // namespace core
