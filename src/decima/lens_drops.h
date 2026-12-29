// Rain on the lens of the game's camera: a particle effect that the game holds before the camera, so that its drops turn with the
// head and bend what is behind them. DS2 1.10.89.0, see the hook map.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::lens_drops {

// Asked by the particle jobs once a frame for every effect of the world, from any of their threads. The answer 0 takes the effect
// out and frees its particles: the game's own answer for one that is off or too far away. With 1 it runs, and starts over when it
// was out.
using State = std::uint32_t(void* job, void* instance, const void* resource, std::int32_t frame, std::int32_t cameras,
                            const double* camera_positions);
inline constexpr Signature kState{"Particle effect state for a frame",
                                  "48 89 4C 24 08 56 57 41 55 41 57 48 81 EC 98 00 00 00 80 BA 44 02 00 00 00"};
inline constexpr std::uint32_t kOut = 0;

// The table of the game's own ParticleEffectResource, checked against the type's record. 0 when it is not what was read.
std::uintptr_t ResourceTable() noexcept;

// The effect that was seen drawing them, by its name in the game's data. Five more of the 1,717 effects that the game had loaded are
// made like it, and nobody has seen yet what they show: a blow or a splash must not go by accident, so they stay.
inline constexpr std::array<std::uint8_t, 16> kDrops{0xAC, 0x40, 0xF7, 0x7D, 0x71, 0xC9, 0x4B, 0x66, 0xAB, 0xB3, 0x12, 0x97, 0x7B, 0x2F, 0x63, 0x69};

// Whether an effect is these drops: it has their name, the camera carries it, and most of its systems live in the camera's own space.
// False when any of it cannot be read. It is asked for every effect in every frame, so it looks at one byte first.
bool Is(const void* resource, std::uintptr_t table) noexcept;

// The name in the game's data of any particle effect.
std::optional<std::array<std::uint8_t, 16>> NameOf(const void* resource, std::uintptr_t table) noexcept;

}  // namespace decima::lens_drops
