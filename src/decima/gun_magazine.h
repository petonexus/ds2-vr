// The loose magazines of the player's own long gun. In its reload the game makes two entities of the gun's own model, the empty
// one and the fresh one, and lets the animation of the body move them. The mod asks for the same pieces without that animation:
// the empty one falls, the fresh one goes into the left hand and then into the gun. One gun of the game does as much by itself,
// in the same update that the mod waits for (its slot 32 at RVA 0x201D1B0).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "core/pose.h"
#include "decima/gun_ammo.h"
#include "decima/signatures.h"

namespace decima {

// A gun's own update, virtual slot 32 of its behaviour, once a frame on the thread that updates the weapon while it is out.
using GunUpdate = void(void* behaviour, float seconds);
inline constexpr Signature kGunUpdate{
    "Gun behaviour update, virtual slot 32", "48 89 5C 24 08 57 48 83 EC 20 4C 63 91 A0 05 00 00 48 8B D9"};
inline constexpr Signature kMakeMagazines{
    "Weapon makes its loose magazines, virtual slot 40", "48 8B 89 C0 21 00 00 48 8B 01 48 FF A0 B0 00 00 00 CC CC CC"};
inline constexpr Signature kTakeMagazines{
    "Weapon takes its loose magazines back, virtual slot 41", "48 8B 89 C0 21 00 00 48 8B 01 48 FF A0 B8 00 00 00 CC CC CC"};
inline constexpr Signature kSeatMagazine{
    "Loose magazine goes to the weapon",
    "48 8B 41 68 48 85 C0 74 1A 4C 8B 00 4D 85 C0 74 12 48 8B 40 08 48 C1 E8 34 84 C0 79 06 4D 8B 40 20"};
inline constexpr Signature kDropMagazine{
    "Loose magazine falls", "40 53 48 83 EC 30 33 D2 48 8B D9 E8 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? C5"};
inline constexpr Signature kHoldMagazine{
    "Loose magazine goes to a joint of an entity",
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 83 B9 E0 03 00 00 00"};
inline constexpr Signature kLinkToJoint{
    "Mover follows a joint at an offset", "48 8B 42 08 48 39 81 D8 00 00 00 48 8B 02 41 0F 94 C0 48 39 81 D0 00 00 00"};
inline constexpr Signature kShowMagazine{
    "Loose magazine hides or shows", "48 89 5C 24 08 57 48 83 EC 20 48 8B F9 45 33 C0 48 8B 89 D8 03 00 00"};
inline constexpr Signature kShowGunPart{
    "Weapon shows or hides one of its mesh parts", "83 FA FF 0F 84 ?? ?? ?? ?? 57 48 83 EC 20 48 89 74 24 38 41 0F B6 F8"};
inline constexpr Signature kLoadGun{
    "Gun loads from its reserve, virtual slot 67",
    "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 03 48 8B CB FF 90 90 02 00 00 48 8B CB 48 83 C4 20"};
// The same with a last call that shows the rounds in the drum.
inline constexpr Signature kLoadDrum{
    "Revolver loads from its reserve, virtual slot 67",
    "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 03 48 8B CB FF 90 90 02 00 00 48 8B CB E8 ?? ?? ?? ?? 44 8B 83 24 06 00 00"};

struct MagazineCalls {
    void (*make)(void* weapon);
    void (*take_back)(void* weapon);
    void (*seat)(void* magazine);
    void (*drop)(void* magazine);
    void (*hold)(void* magazine, void* parent, const void* joint);
    void (*link)(void* mover, const void* link);
    void (*show)(void* magazine, bool hide);
    void (*part)(void* weapon, std::int32_t part, bool visible);
    void (*load)(void* behaviour);
    void (*load_drum)(void* behaviour);  // null when this build has none, and the revolver keeps the game's reload
};

struct MagazineTables {
    GunAmmoTables ammo;
    std::uintptr_t resource;  // table of the resource that a loose magazine is made from
    MagazineCalls calls;
    std::uintptr_t drum = 0;  // the behaviour table of the revolver, when it loads as known
};
// `find` gives the place of a signature, or null. Nothing unless every one of them is there and the tables of the weapon and
// of its behaviours name the very functions that were found.
std::optional<MagazineTables> ResolveMagazineTables(void* (*find)(void* context, const Signature& signature), void* context) noexcept;

// The player's gun, when its magazine can leave it and come back by hand.
struct GunMagazine {
    std::uintptr_t weapon, behavior;
    std::uintptr_t joint;  // of the player's hand that carries a magazine, as the weapon names it
    std::int32_t part;     // the mesh part of the gun that is its magazine
    std::uint32_t loaded, reserve;
    bool dry, spare, full;                   // nothing loaded; something left to load; no room for more
    std::array<std::uintptr_t, 2> loose{};   // the empty one and the fresh one, both or neither
    bool at_gun = false;                     // the empty one is where the gun is
    bool drum = false;                       // a revolver: the game loads it, and has no magazine to show
    std::uintptr_t gun_joint = 0;            // name of the attachment from the magazine resource
};
// On the thread of the update, with the behaviour that is being updated. Nothing for a gun that this build may load in another
// way. A revolver has neither joint nor part nor loose magazines, and the steps below skip what it does not have.
std::optional<GunMagazine> ReadGunMagazine(const void* behaviour, const Gun& gun, const MagazineTables& tables) noexcept;

// Whether the weapon still uses the behaviour that was read. A second fire mode has another one, which may have no magazine.
bool InUse(const GunMagazine& gun) noexcept;
// Whether a hand can load the gun: one of the plain type with a magazine of its own, or the revolver.
bool LoadsByHand(std::uintptr_t weapon) noexcept;
// Whether the second fire mode of a weapon is in use and loads from no magazine that the hands could change.
bool SecondModeWithoutMagazine(std::uintptr_t weapon) noexcept;

// What the player sees of one loose magazine, for a trial.
struct LooseMagazine {
    bool visible = false;
    std::uint32_t motion = 0;  // 2 attached, 3 falling
    std::array<double, 3> position{};
};
std::optional<LooseMagazine> ReadLooseMagazine(std::uintptr_t magazine) noexcept;
// For a pose measurement on this same gun update. A visible piece can still be changing parents.
bool OnMagazineJoint(const GunMagazine& gun, bool in_hand) noexcept;

// The steps, each in the order in which the game takes it.
bool LoosenMagazine(const GunMagazine& gun, const MagazineTables& tables);  // the empty one takes the place of the gun's own
void DropMagazine(const GunMagazine& gun, const MagazineTables& tables);
void TakeMagazine(const GunMagazine& gun, std::uintptr_t player, const MagazineTables& tables);
// The game hangs it by its top from the joint, which lies at the wrist. Once it hangs there, this moves it into the palm, at
// `place` in the axes of the joint. False while it is not on that joint yet. Free to call in each update.
bool PlaceMagazine(const GunMagazine& gun, const core::Pose& place, const MagazineTables& tables) noexcept;
void PutMagazineAway(const GunMagazine& gun, const MagazineTables& tables);  // out of the hand, and not yet in the gun
void SeatMagazine(const GunMagazine& gun, const MagazineTables& tables);     // and the game loads the gun
void RestoreMagazine(const GunMagazine& gun, const MagazineTables& tables);  // the gun is whole again, whatever was under way

}  // namespace decima
