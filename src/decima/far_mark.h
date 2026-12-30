// The game's own mark (EDSFunction 169, Common_Marker), which its first person offers on X: whether X would mark now, and the place that
// it would mark.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "core/far_mark.h"
#include "decima/camera_look.h"
#include "decima/ride_offer.h"
#include "decima/signatures.h"

namespace decima {

struct MarkReading {
    core::MarkOffer offer = core::MarkOffer::None;
    unsigned words = 0;  // that stand beside the button, or zero while nothing is published
    unsigned other = 0;  // the function that shares the button now, or zero
    bool listed = false, refused = false;
};
// Empty while the game writes its list of buttons, or without this player. Read only.
std::optional<MarkReading> ReadMarkOffer(std::uintptr_t player, const RideTables& tables) noexcept;

// The first person marks only when the player chose that view himself: a view that something forces leaves a no at the module's +0xF4.
// Writes the yes, after the module chose and before its update. False when it is there already, or for another module.
bool OfferMark(void* module, std::uintptr_t first_person, const void* rider = nullptr) noexcept;

// Finds what the middle of the view stands on, from the mode's place at +0xFD0 and its turn at +0xFF0. Once per frame, inside the camera's
// update, before the module offers the mark.
using LookPlace = void(void* mode, float seconds);
inline constexpr Signature kLookPlace{
    "DSCameraMode place looked at",
    "48 8B C4 48 89 58 10 48 89 70 18 48 89 78 20 55 41 54 41 55 41 56 41 57 48 8D A8 18 FC FF FF 48 81 EC C0 04 00 00"};
bool IsLookPlace(const void* match) noexcept;

// The mod turns the picture with the head and leaves the game's camera level, so the game would mark what lies ahead of the body. Turns
// the camera's direction to `look` for that one call. A rider requires that player's live driving view. Otherwise only on foot.
struct LookTurn {
    std::array<float, 4> before{};
};
std::optional<LookTurn> TurnLook(void* mode, std::uintptr_t first_person, CameraLook look, const void* rider = nullptr) noexcept;
void PutLookBack(void* mode, const LookTurn& turn) noexcept;

struct LookedAt {
    bool found = false;               // the view stands on something near enough
    std::array<double, 3> place{};    // in the world
};
std::optional<LookedAt> ReadLookedAt(const void* mode) noexcept;
// The marks that the game keeps: how many, and the one that lies nearest to a place. For the trials. What a press writes for the marker
// controller is gone in the next frame, so only this list says that a mark was made.
struct Marks {
    unsigned count = 0;
    std::array<float, 3> nearest{};
};
std::optional<Marks> ReadMarks(std::uintptr_t keeper, const std::array<double, 3>& place) noexcept;
// Writes where the marks in use stand to `places`, as many as fit, and says how many.
std::size_t ReadMarkPlaces(std::uintptr_t keeper, std::span<std::array<float, 3>> places) noexcept;
std::uintptr_t MarkKeeper() noexcept;

}  // namespace decima
