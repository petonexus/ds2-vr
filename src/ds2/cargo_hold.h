// How a hand takes a piece of cargo from the ground: by the game's own handle, or by the nearest edge. By an edge the piece
// keeps the turn that it had in the hand when the grip closed, and the edge lies in the palm of the glove that is drawn. That
// glove can be a forearm away from the controller, where the arm does not reach the ground.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "core/cargo_hold.h"
#include "core/cargo_place.h"
#include "core/live.h"
#include "core/pose.h"
#include "decima/arm_pose.h"
#include "decima/hand_cargo.h"

namespace ds2 {

// Without the mover as this build has it, every piece hangs by its handle, as before.
void StartCargoHold(const live::Host& host);
void StopCargoHold();

// After each pose of the player's model: where the wrist joints are in it, and which hands hold something.
struct Wrists {
    std::uintptr_t player;
    std::array<int, 2> joints;  // left, right
    std::array<bool, 2> holding;
    std::array<std::uint64_t, 2> pieces;  // which, or decima::kNoPiece as long as it is not known
    std::array<std::optional<core::PalmNow>, 2> palms;  // of the gloves that are drawn
    std::array<std::uint64_t, 2> also{decima::kNoPiece, decima::kNoPiece};  // the piece of the other hand that this one holds with it
};
// Which hands of `also` have gone away from the piece.
std::array<bool, 2> FeelCargoHold(std::uint64_t now, const Wrists& wrists);
// How far the fingers of each hand close round its piece, for the pose that comes next. Nothing for a hand without one, and for
// one that has its piece from the game, as from the back: that keeps the game's fingers.
std::array<std::optional<core::HandCurl>, 2> CargoCurls();

struct CargoTake {
    std::optional<core::CargoGrip::By> by;  // nothing where the hand only reaches the piece: it hangs by its handle
    std::uintptr_t piece = 0;
    std::optional<core::Pose> in_wrist;     // for an edge
    std::optional<core::CargoBox> box;      // as it lay
    std::optional<core::Pose> handle;       // in its own axes, where the piece goes over from `in_wrist` to hang by its handle
};
// The box of a loose piece in the space of the palms, which is the body's.
std::optional<core::CargoBox> CargoBoxIn(const decima::LoosePiece& piece, const decima::BodyFrame& body);
// The loose piece nearest to this hand, for the report only.
void SeeCargo(std::size_t side, const decima::LoosePiece* piece, const std::optional<core::CargoBox>& box);
// How this hand would take the piece that it chose. Nothing when it touches the middle of a face.
std::optional<CargoTake> TakeCargoBy(std::size_t side, const decima::LoosePiece& piece, core::Vec3 palm,
                                     std::optional<core::Vec3> glove, const std::optional<core::CargoBox>& box);
// Whether a hand here has hold of the piece that the other hand is taking or has, by the same rule.
bool HoldsToo(std::uintptr_t piece, std::uint64_t id, core::Vec3 palm, std::optional<core::Vec3> glove, const core::CargoBox& box);
// The other hand goes on with the piece of this one, which stays where it is. A hand at its handle takes it by the handle.
CargoTake TakeOver(std::size_t from, std::uintptr_t piece, std::uint64_t id);
// Whether a piece beside the one whose face refused the hand may come instead: by its handle, or where the hand is at its edge.
bool HoldsBesideAFace(const CargoTake& take, core::Vec3 palm, std::optional<core::Vec3> glove, const std::optional<core::CargoBox>& box);
// The game took the request for this piece.
void KeepCargoAsTaken(std::size_t side, std::uint64_t id, const CargoTake& take);

std::string CargoHoldReport();  // left and right

}  // namespace ds2
