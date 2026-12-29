// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/projection.h"
#include "decima/eye_records.h"

namespace decima::water {

inline constexpr Signature kPrepare{
    "WaveParticleSurfacePrepare", "48 89 5C 24 10 48 89 74 24 18 57 41 54 41 55 41 56 41 57 48 81 EC 50 03 00 00 48 8B 81 28 03 00 00"};
inline constexpr Signature kClip{
    "WaterPatchPlanes", "40 53 48 83 EC 40 C4 C1 7B 10 58 10 C5 FA 6F 25 ?? ?? ?? ?? C4 C1 7B 10 68 08 C5 E9 57 D2"};
using Prepare = void(const void* job);
using Clip = void*(void* planes, const void* frustum, const void* origin);

void Track(const void* record, const ViewFrustum& centre, const std::array<core::Frustum, 2>& fields,
           float separation) noexcept;
void Reset() noexcept;

enum class Reason : unsigned { Untracked, Source, Record, Stamp, Camera, Covered, Matched, Count };

// One private frustum per synchronous preparation, even on concurrent workers.
// The engine still computes all six planes relative to the original mesh origin.
class Surface {
public:
    explicit Surface(const void* job) noexcept;
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface();

    static const void* Frustum(const void* source) noexcept;

    Reason reason() const noexcept { return reason_; }
    unsigned applied() const noexcept { return applied_; }
    unsigned other() const noexcept { return other_; }

private:
    Surface* previous_;
    const void* source_{};
    alignas(16) std::array<std::byte, 0x60> private_{};
    Reason reason_{Reason::Untracked};
    unsigned applied_{}, other_{};
};

}  // namespace decima::water
