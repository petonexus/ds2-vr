// Where the game listens from. DS2 1.10.89.0.
#pragma once

#include <array>
#include <optional>

#include "decima/signatures.h"
#include "decima/view_source.h"

namespace decima {

// A place in the world as the engine's nodes keep it. Z is up.
struct WorldPlace {
    std::array<double, 3> position;
    std::array<float, 3> right, forward, up;
    float padding;
};
static_assert(sizeof(WorldPlace) == 0x40);

// Once per frame the game moves its one sound listener to its own camera, or to a place of the scene's choosing.
using MoveSoundListener = void(void* listener, const WorldPlace* place);
inline constexpr Signature kMoveSoundListener{
    "SoundListener move",
    "48 89 5C 24 18 57 48 81 EC 80 00 00 00 C5 F8 29 74 24 70 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 60 C5 F8 10 41 20"};

// What Wwise is told about every object that sounds, and about the listener, which is object 0. DS2.exe exports it. Y is up.
struct SoundPlace {
    std::array<float, 3> front, top;
    std::array<double, 3> position;
};
static_assert(sizeof(SoundPlace) == 0x30);
using SetSoundPlace = int(std::uint64_t object, const SoundPlace* place, int flags);
inline constexpr char kSetSoundPlace[] =
    "?SetPositionInternal@SoundEngine@AK@@YA?AW4AKRESULT@@_KAEBVAkWorldTransform@@W4AkSetPositionFlags@@@Z";
inline constexpr std::uint64_t kSoundListener = 0;

std::optional<WorldPlace> ReadPlace(const WorldPlace* place) noexcept;
std::optional<WorldPlace> ReadPlace(const SoundPlace* place) noexcept;  // without `right`

// The listener where the eyes are. None when the game put it somewhere else than at its camera, as a scene may.
std::optional<WorldPlace> ListenAt(const WorldPlace& place, const ViewFrustum& camera, const ViewFrustum& eyes) noexcept;

}  // namespace decima
