// The box in one of his hands, for the label that lies on it before his eyes (issue 140). The game's thread says where it is and
// what it is with each pose of the hands. The headset's thread shows it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "core/cargo_facts.h"
#include "core/case_left.h"
#include "core/hand_grab.h"
#include "core/live.h"
#include "core/spray_hand.h"

namespace decima { struct HandTables; }

namespace ds2 {

struct HandsNow;
struct HeldBox {
    std::uint64_t at;     // the tick of this pose
    std::uint64_t id;     // the game's own for the piece
    core::CargoBox box;   // in the frame of the grips, as xr::BodyFeed has them
    core::CargoFacts facts;
    std::optional<core::CargoGoal> goal;  // of a piece of an order, while label.goal is 1
    float away;           // metres from his eyes to its near face
    bool calm;            // no hand is about to let go of it, and it is on no limb or back that it would stay on
};
// Finds what tells where a piece goes. Off at first: it has never run in the game (live number label.goal).
void StartCargoLabel(const live::Host& host);
// With each new pose, under the lock of the cargo hands and after they have been felt.
void NoteHeldBoxLocked(std::uint64_t now, const HandsNow& hands);
// The one nearer to his eyes, for as long as the poses keep coming.
std::optional<HeldBox> HeldBoxNow(std::uint64_t now);
// Sampling the load never needs permission to grab a piece. A drawn spray actually rules that out.
struct SprayLoad {
    std::size_t pieces = 0, read = 0, cased = 0, unmeasured = 0;
    std::optional<std::size_t> native_pieces;
    std::uint64_t sample = 0, cohort = 0;
    bool complete = false;
    std::optional<std::uint8_t> tracked;  // the initial worst case, even if a different one becomes the current worst
    std::optional<core::SeenCase> worst, left;
};
void NoteSprayLoad(std::uint64_t now, std::uintptr_t player, const decima::HandTables& tables, std::optional<bool> left);
SprayLoad SprayLoadNow(std::uint64_t now);
std::string SprayLoadJson(const SprayLoad& sample);
std::string HeldBoxReportLocked(std::uint64_t now);  // as JSON, with the length of the name in place of it

// The values of one piece as JSON, for this report and that of the list.
std::string DescribeFacts(const core::CargoFacts& facts);

}  // namespace ds2
