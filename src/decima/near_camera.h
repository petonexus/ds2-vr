// What the game fades because it stands at its camera, and how to tell a person among it. DS2 1.10.89.0.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "decima/arm_pose.h"
#include "decima/signatures.h"

namespace decima {

// Whether the game's camera is in or right next to the entity of a DSMeshAlphaComponent. While it is, the game lowers the
// entity's opacity, so that nothing comes between its camera and the player. It only reads, on the engine's workers.
using NearCameraTest = bool(void* component);
inline constexpr Signature kNearCameraTest{"DSMeshAlphaComponent camera test",
                                           "48 8B C4 48 89 70 10 57 48 81 EC E0 00 00 00 C5 F8 29 70 E8"};

// The primary tables of the seven movers that people walk with, where this build has them: all zero when the match of
// the signature is not where this build has it.
struct PeoplesMovers {
    std::array<std::uintptr_t, 7> tables{};
    std::array<std::uintptr_t, 2> vehicles{};
};
PeoplesMovers PeoplesMoversAt(const void* signature_match) noexcept;

// The entity of a component when it walks with one of those movers: a person. Null for the player, a shelter, cargo,
// anything without a mover, and when nothing is known.
const void* PersonOf(const void* component, const PeoplesMovers& movers) noexcept;

using ApplyModelVisibility = void(void* component);
inline constexpr Signature kApplyModelVisibility{"DSPlayerModelControlComponent visibility",
                                                 "40 53 55 57 41 54 41 55 48 83 EC 50 8B 81 8C 2D 00 00 4C 8D 25 17 80 32 02"};
bool IsApplyModelVisibility(const void* match) noexcept;
using ModelVisibilityCall = void(void* component, void* context);
// Run the native resolver with the first-person camera's own shadow-only reason lifted for this player. The game raises it on the
// board, on the floating carrier, while the breath is held and with its camera against a wall. True when it was up.
bool ApplyShownBody(void* component, const void* player, ModelVisibilityCall* apply, void* context);

// Only the verified truck and motorcycle entities. An unidentified component retains its normal fade.
struct VehicleFade {
    enum Opacity { Unknown, Invisible, Partial, Opaque, Count };
    bool bike = false;
    Opacity opacity = Unknown;
};
bool VehicleAtCamera(const void* component, const PeoplesMovers& movers, VehicleFade* observation = nullptr) noexcept;

struct DrivenSample {
    const void* entity;
    float opacity;
    bool bike;
    std::uintptr_t driver;
};
// The local ride plugin's still-bound truck or bike, even when no proximity test ran.
std::optional<DrivenSample> DrivenVehicle(const void* state, const void* player, const PeoplesMovers& movers) noexcept;
// VehicleEntity replaces the result of the proximity test in this response. It has already run when we inspect it.
using VehicleMeshAlpha = void(void* vehicle, void* message);
inline constexpr Signature kVehicleMeshAlpha{"VehicleEntity mesh opacity",
                                             "C5 FA 10 81 60 05 00 00 C5 FA 11 42 10 C3"};
bool IsVehicleMeshAlpha(const void* match) noexcept;
bool ShowDrivenVehicle(const void* vehicle, void* message, const DrivenSample& local, const PeoplesMovers& movers,
                       unsigned camera_set) noexcept;
// The answer of the floating carrier's cord to the same message. In first person it takes itself to zero while a player rides the
// carrier. The carrier itself only fades by the camera test above, since the rider's eyes are over it.
using CarrierMeshAlpha = void(void* carrier, void* message);
inline constexpr Signature kCarrierMeshAlpha{"DSHoveringCartCodeComponent mesh opacity",
                                             "40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B DA 4C 8B C1 48 85 C0 74 2A "
                                             "48 8B 48 40 48 63 40 38 48 8D 14 C1 48 3B CA 74 19"};
bool IsCarrierMeshAlpha(const void* match) noexcept;
inline constexpr std::int32_t kRideFloater = 29;  // the action that DSPlayerRideFloaterActionPlugin starts
bool RidesCarrier(const void* player) noexcept;
const void* EntityOf(const void* component) noexcept;  // the owner of an entity component, or null
const void* CarrierOfCord(const void* cord) noexcept;  // the carrier that the cord component above hangs from, or null
// Whether the component is of that carrier or of what stands on it: its load. Not of its rider, nor of what he wears.
bool OnCarrier(const void* component, const void* carrier, const void* rider) noexcept;
// Whether the component is of the player's body or of what hangs from it: his backpack, and the cargo that hangs from that.
bool OnPlayer(const void* component, const void* player) noexcept;
// The opacity that a mesh opacity message asks for, or empty for any other message.
std::optional<float> AskedOpacity(const void* message) noexcept;
// Put back what the message asked for before the carrier answered it with zero. False when there is nothing to put back.
bool ShowRiddenCarrier(void* message, std::optional<float> asked) noexcept;
// What the backpack and every piece of cargo answer to the same message: never more than their own opacity.
using GearMeshAlpha = void(void* component, void* message);
inline constexpr Signature kBackpackMeshAlpha{"DSBackpackComponent mesh opacity",
                                              "48 89 5C 24 10 57 48 83 EC 50 80 B9 0A 02 00 00 00 48 8B FA 48 8B D9 74 18"};
inline constexpr Signature kCargoMeshAlpha{"DSRealizedBaggageComponent mesh opacity",
                                           "C5 FA 10 42 10 C5 FA 5D 89 E8 02 00 00 C5 FA 11 4A 10 C3"};
bool IsBackpackMeshAlpha(const void* match) noexcept;
bool IsCargoMeshAlpha(const void* match) noexcept;
// The box of something that hangs from the player, in its own axes, and how many entities there are from it up to him. In a vehicle
// his backpack hangs from it beside him, and not from him. So a piece in the slot of his back, `back`, is his as well, and so is a
// backpack, `pack`, that one of these hangs from or that hangs from the same entity as he does. These have no links to him.
struct WornBox {
    const void* entity = nullptr;
    BodyFrame frame;
    core::Vec3 low, high;
    int links = 0;
};
std::optional<WornBox> WornBy(const void* component, const void* player, std::span<const void* const> back = {}, bool pack = false) noexcept;
// How an entity hangs from others, for the report: those above it in turn, whether its place and its box can be read, and its mover's table.
struct Hanging {
    std::array<const void*, 6> above{};
    int count = 0;
    bool placed = false;
    std::array<float, 8> box{};
    std::uintptr_t mover = 0;
};
Hanging HangsFrom(const void* entity) noexcept;
// Lower the opacity that such a message carries now. False when it carries less already, or is another message.
bool DimMesh(void* message, float most) noexcept;
// Make it full. Asked before the handler answers, so that a piece still takes its own opacity from it.
bool FillMesh(void* message) noexcept;
// The vehicle's own camera fade, once in each update of a truck or motorcycle. With nobody driving, it puts the game's camera
// in the vehicle's space and takes the opacity at +0x560 to zero inside its box or closer than half a metre, at once in first
// person. A value of zero or more at +0x564 is taken for that update as the opacity, and set back to -1.
using VehicleCameraFade = void(void* vehicle);
inline constexpr Signature kVehicleCameraFade{"VehicleEntity camera fade",
                                              "48 8B C4 53 48 81 EC D0 01 00 00 C5 F8 29 70 E8 C5 F8 29 78 D8"};
bool IsVehicleCameraFade(const void* match) noexcept;
bool IsMotorcycle(const void* vehicle, const PeoplesMovers& movers) noexcept;
// Ask the game for full opacity of a verified truck or motorcycle, where it has asked for none of its own. False when nothing was
// written. Which vehicle is the player's own to keep as it is, is for the caller to say.
bool KeepVehicleVisible(void* vehicle, const PeoplesMovers& movers) noexcept;

}  // namespace decima
