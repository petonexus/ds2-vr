#pragma once

#include "core/eyes.h"
#include "decima/arm_pose.h"

namespace decima {

using PlacementUpdate = void(void* component);
inline constexpr Signature kPlacementUpdate{
    "Construction imaginary mesh update, virtual slot 17",
    "40 56 57 48 81 EC 48 0B 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 20 0B 00 00 48 8B 05 ?? ?? ?? ?? 33 F6 48 8B F9"};

using BuildabilityContext = void*(void* context, void* request);
inline constexpr Signature kBuildabilityContext{
    "Construction buildability evaluator context",
    "40 53 48 81 EC 00 01 00 00 48 8D 05 ?? ?? ?? ?? 48 8B D9 48 89 01 4C 8B CA 33 C0 48 89 41 08 48 89 81 90 00 00 00"};

using FieldRopePlacementOffset = void(void* component, void* transform);
inline constexpr Signature kFieldRopePlacementOffset{
    "Field rope placement offset, virtual slot 21",
    "40 53 48 83 EC 60 4C 8B 41 30 48 8B DA 49 83 C0 70 48 8D 54 24 20 48 8B CB E8 ?? ?? ?? ?? C5 FC 10 00"};

// Convert the placed OpenXR aim into the game's world transform, using the neutral first-person frame.
std::optional<BodyFrame> PlacementHand(const BodyFrame& neutral, const core::Pose& aim) noexcept;

// The request lives in the imaginary-mesh update's stack frame. Its transform begins at byte 8.
bool RedirectPlacement(void* request, std::uintptr_t preview, const BodyFrame& hand) noexcept;
bool IsPlacementRequest(const void* request, std::uintptr_t preview) noexcept;
bool RedirectPlacementTransform(void* transform, const BodyFrame& hand) noexcept;
std::uintptr_t ImaginaryMeshOwner(const void* component) noexcept;
bool IsFieldRopeMesh(const void* component, std::uintptr_t selector) noexcept;

}  // namespace decima
