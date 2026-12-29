// How the game hangs a piece of cargo in a hand. Its mover puts a handle of the piece, which is a joint of the piece's own
// model, on a hook that the slot fixes to a joint of the player. Without a handle it hangs the piece from the hook at a matrix
// of the mover. The mod only changes which of the two it is, and only while the game places the piece: between two frames the
// mover is as the game left it, so nothing has to be put right when the mod stops or a hand lets go.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/arm_pose.h"
#include "decima/signatures.h"

namespace decima {

// Places a carried piece, and a held weapon, every frame. `settle` lets the swing of some pieces move on.
using HangPiece = void(void* mover, bool settle);
inline constexpr Signature kHangPiece{
    "CustomizedAttachToHelperMover virtual slot 43", "48 8B C4 53 57 41 54 41 57 48 81 EC A8 02 00 00 C5 F8 29 70 C8"};

struct HangTables {
    std::uintptr_t mover, component, resource, model, skeleton;
};
// Nothing unless the types are as known and the mover's table names the function that was found.
std::optional<HangTables> ResolveHangTables(const void* hang) noexcept;

// The entity of a piece, which stays the same when it goes into a hand.
std::uintptr_t PieceEntity(std::uintptr_t piece, std::uint64_t id) noexcept;
// Where the handle that the game's hands take this piece by is, in the axes of its entity. It is data of the piece, so it is
// known while the piece still lies free, with the handle folded in. Nothing for a piece without one.
std::optional<core::Pose> ReadPieceHandle(std::uintptr_t piece, std::uint64_t id, const HangTables& tables) noexcept;

// Cheap, for every mover of the game: the entity that it moves.
std::uintptr_t MovedEntity(const void* mover) noexcept;
// How a mover hangs a piece.
struct Hung {
    int joint;         // of the player's model, that carries the hook
    core::Pose hook;   // in that joint
    bool swings;       // the piece trails behind the hook, by the places that it had in the calls before
};
std::optional<Hung> ReadHung(const void* mover, std::uintptr_t entity, const HangTables& tables) noexcept;
// Only inside HangPiece, around the game's own function, for a mover that ReadHung has just read. HangAt has the piece hang at this
// matrix, without its handle, and gives what the game had there. HangAsBefore puts that back.
struct GamesHang {
    alignas(16) std::array<std::byte, 0x50> handle;
    std::array<std::array<float, 4>, 4> local;
    std::uint8_t local_is_identity;
};
GamesHang HangAt(void* mover, const core::Pose& local) noexcept;
void HangAsBefore(void* mover, const GamesHang& before) noexcept;

}  // namespace decima
