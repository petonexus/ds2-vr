// What one BodyFeed::Send knows of its frame. Each gesture has a file of its own and leaves here what the next ones need.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>

#include "xr/body_feed.h"

namespace xr {

struct BodyFeed::Step {
    const StereoFrame& frame;
    const ControllerFrame& controllers;
    const HandInput& thumb;  // the right controller, whose stick turns
    std::uint64_t now;       // the game's clock
    std::uint64_t located = 0;  // the display's clock, which tells poses apart even when the game clock repeats

    // The room: before the turn by stick, and before any gesture changes a key.
    core::HeadSample eyes_before_turn{};
    std::array<std::optional<core::Pose>, 2> physical{};
    std::optional<core::Pose> points{};  // where the right controller points
    core::PadSticks sticks{};
    core::PadKeys physical_keys{};
    std::array<std::uint8_t, 2> physical_pedals{};
    std::array<bool, 2> pedal_tracked{};
    int other_buttons = 0;  // all but the shoulder buttons, which are the grips
    float before = 0;       // the turn by stick when the frame began
    bool check_pedals = false, repeated = false, centred = false, bound = false;
    bool same_tracking = false, same_right = false;  // no hand, or not the right one, lost its pose since the last frame

    // What goes to the game.
    core::HeadSample head{};
    core::GripSample grips{};
    core::PadSample pad{};

    // The last frame.
    core::Magazines in_hand{};
    unsigned previous_requests = 0;
    bool previous_warning = false;

    // The gestures of this frame.
    core::GripSample hands{};
    std::optional<core::ReloadTarget> target{};
    bool on_foot = false, undisturbed = false, gestures = false;  // the last: a gesture on foot may be read at all
    bool gun_used = false;  // it is aimed, held by both hands, fired or loaded, and not only carried
    bool strap_in_use = false, strap_asked = false, both_straps = false, guarding = false, punch = false, recall = false, cargo_attack = false, cargo_requested = false;
    bool foot = false;         // on foot, also while the game's word on it is missing for a few frames
    bool moves = false;        // a gesture of body_moves.cpp has a say in the triggers or the stick
    bool against = false;      // the arms go against each other as in a run: only one that is stretched out strikes
    bool swinging = false;     // the hands do something else, so they do not strike
    bool runs = false;         // and the player runs with them
    bool braced = false;       // both straps, by open arms or by the grips
    unsigned caught_straps = 0;  // newly closed hands, for one tick each after the arms reply
    bool left_pressed = false, carrying = false, waits = false, seated = false, reload = false, reload_requested = false;
    bool awaiting_reload = false, reload_guard = false;

    // Whether the pad waits for the arms, and why.
    int leaving = 0;
    bool ride_mark = false;
    bool defer = false, triggers = false, changed_stick = false, raw_vehicle_stick = false;
    bool cab_hand = false, cab_controls = false, bar_hands = false, bar_controls = false, aiming_hand = false;
    bool board_gestures = false, board_controls = false;

    // The reply of the arms.
    std::string arms{};
    std::optional<bool> weapon{}, reported_vehicle{}, vehicle{};
    bool duplicate = false, reload_hand_busy = false;
    bool hand_spared = false;  // called busy only while the gun rises, so a magazine in it stays
    bool wheeled = false, truck = false, motorcycle = false, changed_ride = false, vehicle_pedals = false;
};

inline constexpr auto kChoiceKeys = core::kPadA | core::kPadB | core::kPadX | core::kPadY | core::kPadRightStick |
                                    core::kPadRight | core::kPadRightShoulder | core::kScanButton;

inline bool Idle(core::PadStick stick) { return std::abs(stick.x) < 5500 && std::abs(stick.y) < 5500; }
// Within .30 of the travel. A worn stick with the thumb at rest on it says up to .25, which is not a push.
inline bool Rests(core::PadStick stick) { return std::hypot(float(stick.x), float(stick.y)) < 9830; }

}  // namespace xr
