#pragma once

#include <array>
#include <span>

#include "core/grenade_state.h"
#include "core/pose.h"
#include "decima/gun_aim.h"

namespace decima {

using GrenadeCreate = void*(const void* block);
using GrenadeThrow = void(void* behavior);
using NativeFireIntent = bool(void* attack);
using GrenadePreview = void(void* reticle, float seconds);
using GrenadeVelocity = float*(void* behavior, float* output, const float* direction);
inline constexpr Signature kGrenadePreview{
    "Player's throw preview", "4C 8B DC 53 57 41 55 48 81 EC 70 03 00 00 48 8B 05"};
inline constexpr Signature kGrenadeVelocity{
    "Hand throw velocity, virtual slot 55", "40 53 48 83 EC 40 4C 8B 99 88 03 00 00 48 8B DA 48 8B 81 B0 05 00 00"};
// The launchers' own slot 55. Same arguments, same answer: the unit direction times the speed of the round.
inline constexpr Signature kLauncherVelocity{
    "Launcher velocity, virtual slot 55", "C4 C1 78 10 20 48 8B 81 B0 05 00 00 4C 8B CA C5 D8 59 DC"};
bool GrenadePreviewSite(const void* match) noexcept;
bool OwnsPreview(const void* reticle, const Gun& gun) noexcept;  // the preview is of this very weapon
bool GrenadeOwnsPreview(const void* reticle, const Gun& gun) noexcept;
// Whether the preview is about to draw the arc: in the aim, while fire is held and in the throw. Hidden in any other state.
bool PreviewDraws(const void* reticle) noexcept;
bool GrenadeVelocitySite(const void* match) noexcept;
// Of a hand grenade, and of the boomerang, which leaves by the same way.
bool ThrownByHand(WeaponGrip grip) noexcept;
bool GrenadeOwnsBehavior(const void* behavior, const Gun& gun) noexcept;

struct GrenadeVelocityOverride {
    std::uintptr_t aim;
    std::array<float, 4> previous;
    bool was_set;
    std::optional<std::array<std::byte, 0x40>> place;  // what stood there, when the start was given as well
    bool place_was_set = false;
};
// The next throw of this grenade goes with that velocity, and from that place when one is given. The turn of the grenade stays the one
// it has in the hand.
std::optional<GrenadeVelocityOverride> TakeGrenadeVelocity(const void* behavior, const Gun& gun, core::Vec3 world,
                                                            const std::optional<std::array<double, 3>>& start = {}) noexcept;
void GiveBackGrenadeVelocity(const GrenadeVelocityOverride& previous) noexcept;
inline constexpr Signature kNativeFireIntent{
    "Attack plugin accepts the native fire input",
    "48 89 5C 24 10 57 48 83 EC 20 48 8B 41 38 48 8B D9 80 B8 04 06 00 00 00 0F 84 ?? ?? ?? ?? 48 8B 79 28"};
bool NativeFireIntentSite(const void* match) noexcept;
inline constexpr Signature kGrenadeThrow{
    "Hand grenade behavior, slot 46",
    "4C 8B DC 53 48 81 EC E0 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 D0 01 00 00 83 B9 BC 05 00 00 00"};
bool GrenadeThrowSite(const void* match) noexcept;
inline constexpr Signature kBoomerangThrow{
    "Boomerang behavior, slot 46", "40 56 48 81 EC 40 01 00 00 83 B9 BC 05 00 00 00 48 8B F1 0F 84"};
bool BoomerangThrowSite(const void* match) noexcept;
// What the boomerang's behaviour writes in each of its updates (0x2013ED0): whether it flies, and whether it came back in this very one.
struct BoomerangFlight {
    bool flying, back;
    bool operator==(const BoomerangFlight&) const = default;
};
// Nothing for any other weapon, or where the bytes are no answer.
std::optional<BoomerangFlight> ReadBoomerangFlight(const Gun& gun) noexcept;
std::optional<std::uint32_t> ReadGrenadeThrowRequest(const void* behavior, const Gun& gun) noexcept;
// The state of the attack plugin in which an aimed weapon fires, in its modes for what is thrown. It asks the behaviour for the
// throw once the animation of the body passes a mark, 0.35 s after it began.
using ThrowState = bool(void* state);
inline constexpr Signature kThrowState{
    "Aimed throw update", "48 89 5C 24 10 56 57 41 56 48 83 EC 20 48 8B 81 90 01 00 00"};
bool ThrowStateSite(const void* match) noexcept;
// Whether this is the local player's own throw of this grenade, still before the mark.
bool ThrowWaits(const void* state, std::uintptr_t player, const Gun& gun, const GunTables& tables) noexcept;
// The game's own word on whether it may leave now. The state asks this at the mark, and a no there ends the throw with the
// grenade still in the hand. On the thread of that update.
bool GrenadeMayGo(const Gun& gun) noexcept;
// The mark is passed for as long as this lives: around one update of a state that waits. The game's own marks stay.
class PassedMark {
public:
    explicit PassedMark(const void* state) noexcept;
    ~PassedMark();
    PassedMark(const PassedMark&) = delete;
    PassedMark& operator=(const PassedMark&) = delete;

private:
    std::uintptr_t marks_ = 0;
};
inline constexpr Signature kGrenadeCreate{
    "Throwable creation", "40 56 48 83 EC 60 48 8B 15 ?? ?? ?? ?? 48 8B F1 8B 82 B0 4A 00 00 90 3B 82 68 4B 00 00 75 08 33"};

// The limits of the aim from the front of the body, in degrees: least and most yaw, then least and most pitch.
using AimLimits = void(void* attack, float* least_yaw, float* most_yaw, float* yaw_rest, float* least_pitch, float* most_pitch,
                       float* pitch_rest);
inline constexpr Signature kAimLimits{
    "Attack plugin's aim limits",
    "48 89 5C 24 10 48 89 74 24 18 4C 89 74 24 20 41 57 48 83 EC 30 48 8B 81 48 01 00 00 45 33 D2 48 85 C0 4D 8B F1"};
bool AimLimitsSite(const void* match) noexcept;
// Whether the limits are asked for by the check that refuses fire. The upper body's animation asks for them too.
bool AimRefusalCaller() noexcept;
bool AimRefusalCaller(std::uintptr_t base, std::span<void* const> stack) noexcept;
// As the check of the frame before left it.
std::optional<core::AimFromBody> ReadAimFromBody(const void* attack, const Gun& gun) noexcept;

struct GrenadeStock {
    std::uint32_t loaded, reserve;
    bool operator==(const GrenadeStock&) const = default;
};
std::optional<GrenadeStock> ReadGrenadeStock(const Gun& gun) noexcept;
std::optional<GrenadeStock> ReadStoredGrenadeStock(const Gun& gun) noexcept;
// Whether none of that grenade is left, in the hand or at the body, where its count in use is none whatever he carries. Not when the
// game does not say.
bool GrenadesGone(const Gun& gun) noexcept;

struct GrenadeLaunch {
    std::uint16_t model;
    std::array<double, 3> start;
    std::array<float, 3> velocity;
};

// The exact handheld grenade call site and its submitted world-space block.
bool GrenadeCreateSite(const void* match) noexcept;
bool GrenadeCreateCaller() noexcept;
bool GrenadeCreateCaller(std::uintptr_t base, std::span<void* const> stack) noexcept;
std::optional<GrenadeLaunch> ReadGrenadeLaunch(const void* block, std::uintptr_t player, const Gun& gun) noexcept;

}  // namespace decima
