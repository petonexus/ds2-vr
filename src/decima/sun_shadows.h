// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "core/projection.h"
#include "decima/eye_records.h"

namespace decima::sun {

inline constexpr Signature kBuild{
    "BuildSunCascades", "40 53 B8 50 10 00 00 E8 ?? ?? ?? ?? 48 2B E0 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 70 0F 00 00"};
using Build = void(const void*, const void*, const void*, const void*, const void*, void*);

inline constexpr Signature kSample{
    "SunShadowSample", "4C 8B DC 53 56 41 55 41 56 41 57 48 81 EC A0 08 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 E0 07 00 00"};
using Sample = void(void*, const void*, const void*, void*, void*, void*, void*, std::int32_t, const void*);

struct alignas(16) Input {
    std::array<std::byte, 0xDF0> bytes;
};

// A stereo pair, or one eye of it drawn alone, may inherit sun cascades computed for the source camera before the renderer
// built either eye. Save the original values, never a reference into an earlier game frame.
void Observe(const EyeRecord& source, const EyeRecords& pair) noexcept;
void Reset() noexcept;
void Listen(bool enabled) noexcept;
bool Listening() noexcept;

// This selection precedes the eye records. Accept only the exact tracked centre stamped by the main producer.
void Track(const void* record, const ViewFrustum& centre, const std::array<core::Frustum, 2>& fields,
           float separation = 0) noexcept;
const void* Select(const void* record, const void* frustum, const void* cache, EyeRecord& copy) noexcept;

// Borrow a private input only for the synchronous calculation. Never patch the atlas or its owner.
bool ForEye(const void* samples, const void* texture_transform, const void* receiver, Input& copy) noexcept;

}  // namespace decima::sun
