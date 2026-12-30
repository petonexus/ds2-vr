// Cargo in the tracked hands. A grip that closes with the palm near a piece lying free asks the game's own hand to take it.
// Opening the hand, grip and trigger both, has the game put it down, or stow it on the back when the hand is behind the
// shoulder. A pause there gives one pulse if the case fits. Two taps confirm its arrival on the back.
// The other hand can close on the piece too: then both turn it, and either keeps it when the other lets go. A small
// piece held against the other upper arm stays there when the hand opens, once the hand has felt the pulse.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/cargo_place.h"
#include "core/hand_curl.h"
#include "core/live.h"
#include "core/pose.h"
#include "core/throw_motion.h"
#include "decima/arm_pose.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"

namespace ds2 {

// Once the tracked hands begin to move the body. Without the game's hands as this build has them it logs and does nothing.
void StartHandCargo(const live::Host& host);
void StopHandCargo();
// Invalidate outstanding gestures immediately, even for a tracking loss between two pose evaluations.
void LoseCargoHands(bool left = true, bool right = true);

// A driver for the native hand callbacks. The body and the player's camera are sampled separately.
struct CargoPose {
    std::uintptr_t player;
    std::uint64_t posed;
    bool Current(std::uint64_t now, std::uintptr_t camera_player, bool another_camera) const;
    static bool Allows(const std::optional<decima::HandState>& state);
};

struct StowConfirmation {
    std::uint64_t started, id;
    enum class Result { Waiting, Arrived, Expired };
    Result Verify(std::uint64_t now, const std::optional<decima::CargoInventory>& cargo) const {
        if (now < started || now - started > 3000) return Result::Expired;
        return cargo && cargo->Unique() && cargo->back.Has(id) ? Result::Arrived : Result::Waiting;
    }
};

struct HandsNow {
    std::uintptr_t player;
    decima::BodyFrame body;                         // the body of this update
    // Left, right: where each controller is in model space, though the arm stops short of it, so a hand at the floor reaches it.
    std::array<std::optional<core::Vec3>, 2> palms;
    std::array<core::HandCurl, 2> curls;             // the grip is the grip, the index the trigger
    std::optional<decima::HandState> held;
    std::array<std::optional<core::Vec3>, 2> shoulders{};  // without them a hand only puts its piece down
    core::Vec3 forward{0, 1, 0}, up{0, 0, 1};               // of the chest
    std::array<std::optional<core::Swing>, 2> swings{};  // model-space velocity captured when a tracked grip opened
    std::array<core::HandCurl, 2> grip_input{};     // accepted input before the visual curl eases toward it
    unsigned paused = 0;
    unsigned elsewhere = 0;  // hands that are closed on a handle or an edge, the left one in bit 0
    bool supporting = false;  // both hands hold one gun
    bool readback = false;  // match held cargo to the periodic confirmed skeleton, not an older hand
    std::array<std::optional<core::Vec3>, 2> glove_knuckles{};  // model-space points on the posed gloves
    std::array<int, 2> wrist_joints{-1, -1};  // of the player's model
    std::array<std::optional<core::PalmNow>, 2> drawn_palms{};  // of the gloves, which can fall short of the controllers in `palms`
    core::Limbs limbs{};
    std::optional<core::Pose> head{};  // of the player, in model space: it looks along its own -z
    std::optional<core::Pose> room{};  // the frame of the grips that xr::BodyFeed sends, in model space
    // The gestures go by his own shoulders. What hangs from the drawn body goes by these, which the menu can have lower.
    std::array<std::optional<core::Vec3>, 2> drawn_shoulders{};
    void SetShoulder(std::size_t side, core::Vec3 drawn, float lower) {
        drawn_shoulders[side] = drawn;
        shoulders[side] = drawn + core::Vec3{0, 0, lower};
    }
    bool CanReachBack(std::size_t side, bool stowing) const;
};
// After each update in which the tracked hands posed the player's model.
void FeelHandCargo(std::uint64_t now, const HandsNow& hands);
void NoteArms(std::uint64_t now, const HandsNow& hands);  // for the log (ds2/arms_log.h)

// What a hand has just done with cargo, for its controller to feel; a later value is the stronger one.
enum class CargoFeel : std::uint8_t { None, WouldStay, PutDown, Taken, Stowed, Blocked };
// What each hand, left and right, did since the last call: once for each piece taken, put down or stowed.
std::array<CargoFeel, 2> TakeCargoFeel();

// For a trial: on the game's next frame, the first piece on the back goes into the empty right hand, as the game's own
// moves between slots do. False when the game's hands are not ready.
bool DropFromBack();

// Physical proximity and outstanding actions are independent during the game's pickup animation.
struct CargoSample {
    std::array<bool, 2> close{};
    std::array<bool, 2> reserved{}, known{};
    std::array<std::optional<std::uint64_t>, 2> held{};
};
CargoSample UpdateCargoSample(std::uint64_t now, const std::array<std::optional<core::Swing>, 2>& swings);

// What the hands asked of the game so far, as a JSON object, with where the nearest free piece and the held one are.
std::string HandCargoReport();
std::string HandCargoInventory();  // on demand only, two matching native slot reads
std::string HandCargoTrace(std::string_view request, bool start);  // exact right-hand piece, optional trace offset

}  // namespace ds2
