#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/signatures.h"

namespace decima {

// The cargo component's free update, called with the frame duration from 0x11B5872.
inline constexpr std::uintptr_t kCargoPhysicsTickRva = 0x11B5BD0;
using CargoPhysicsTick = void(void* component, float seconds);
inline constexpr Signature kCargoPhysicsTick{
    "Cargo component, free physics tick",
    "48 8B C4 53 57 48 81 EC 98 02 00 00 48 89 70 10 48 8B F9 4C 89 60 18 4C 89 70 E0 4C 8B 71 48"};

struct CargoPhysicsFrame {
    std::int32_t native_gate;
    float zero_velocity_seconds;
    std::optional<std::uint8_t> kind;
    std::optional<bool> queued;
    std::optional<core::Vec3> linear, angular;
    std::optional<bool> body;
    std::optional<bool> body_rejects_velocity;
};

// The current component must own the exact free piece and identify the same entity as the piece.
std::optional<CargoPhysicsFrame> ReadCargoPhysics(const void* component, std::uint64_t id) noexcept;

// A piece that was let go as somebody's throw: whether the game still looks for whom it strikes, and whether it has found him.
struct CargoStrike {
    std::array<double, 3> at;  // in the world
    bool on, hit;
};
std::optional<CargoStrike> ReadCargoStrike(const void* component, std::uint64_t id) noexcept;

// The game keeps a folded carrier (TypeOfCase Cart) still for two seconds after every release into the world, however its hand
// let go, so a throw drops on the spot and an opened hand leaves it floating. At entry to the free tick only: true once that
// hold is over, false for a case that never gets one, nothing until this exact piece is free here and held still.
std::optional<bool> EndCargoHold(void* component, std::uint64_t id) noexcept;

// At entry to the free tick only. The native queue must still contain this throw and no angular motion.
bool SupplyCargoSpin(void* component, std::uint64_t id, core::Vec3 linear, core::Vec3 spin) noexcept;

}  // namespace decima
