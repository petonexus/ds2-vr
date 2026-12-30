// The D-pad that the controllers lack. The right hand that stays beside the head, near the right ear, presses the D-pad with its
// stick and nothing else. Brought there it asks once for the scanner as well, and turns nothing. The left hand at the left ear with
// Grip held shows the game's own interface for as long as it does, and its stick goes on walking. In a menu that hand has the D-pad
// too. Terminal lists take directions at the hip. On the ring map, left at the watch or the ear asks for the wheel,
// which keeps the D-pad when the hand is lowered. Away from the ears in the world
// the left stick walks and the right one turns and crouches.
//
//   - The spot is fixed to the head, so it goes where the head turns and tilts. A hand enters it inside `kEnter` and leaves
//     it past `kLeave`, so a thumb that shakes the controller never flickers it. Each hand has the spot on its own side.
//   - At the spot a stick presses one direction at a time, the one it leans to most. It presses at `kPush` and lets go at
//     `kRest`, and the one pressed stays until another is clearly stronger, so a diagonal does not flicker.
//   - A push that began under the other meaning does nothing until the stick has been at rest. A hand that rises to the ear
//     while turning presses no D-pad, and one that leaves it while pushing does not turn.
//   - A hand or a head that is not tracked is away from the ear, and that lets go of the D-pad.
//   - The player feels it, so no look is needed: a light tick when a hand comes to the ear, a softer one when it goes, and a
//     click for each direction the stick presses there. Each is given once, when it happens.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/pad_lease.h"
#include "core/pose.h"
#include "core/rumble.h"
#include "core/wrist.h"

namespace core {

// Other keeps the game's analog menu controls while a previous world camera is still leased. Room is a place of the player's room
// in the ship: first person goes on, with the game's own buttons and none of the gestures of the world.
enum class MenuStick { Analog, TerminalMap, List, Other, Room, RouteMap, Changing };

enum class EarTick : std::uint8_t { None, Leave, Enter, Press };  // a stronger one wins when two wait together

// How each feels in the hand. The headset is where these are judged.
constexpr Tick TickOf(EarTick tick) {
    switch (tick) {
    case EarTick::Enter: return {0.3f, 25};
    case EarTick::Press: return {0.35f, 15};
    case EarTick::Leave: return {0.15f, 20};
    case EarTick::None: break;
    }
    return {};
}

class EarPad {
public:
    // Once per frame, before anything reads the sticks. The head and the grips (left, right) are in one frame, and each is
    // absent when it is not tracked. Takes the stick of a hand that has the D-pad out of `pad` and presses the D-pad with it.
    // `world`: no menu is open, and the panel does not have the controls. `squeeze` is the left Grip, 0 to 1, and none while that hand
    // holds something: cargo, a strap or a magazine. Such a hand has to open before the ear takes its squeeze.
    void Update(const std::optional<Pose>& head, const std::array<std::optional<Pose>, 2>& grips, PadSample& pad,
                MenuStick menu = MenuStick::Analog, bool world = true, std::optional<float> squeeze = {},
                bool right_stick_available = true, bool left_squeeze_available = true);
    bool at_left_ear() const { return hands_[0].at_ear; }
    bool at_right_ear() const { return hands_[1].at_ear; }
    bool on_wheel() const { return wheel_; }  // the wheel over the map is open, and the left stick turns it
    // Whether the game's own interface is wanted in view: the left hand is at the left ear and holds its Grip. It goes as the hand
    // leaves or opens. A hand that closes behind the ear is on its way to the cargo on his back: in twelve recordings of his, 62 visits,
    // Grip closed there four times, from 0.12 m behind the eyes, and never at the ear itself.
    // No button of the game goes with it: held, the scanner's button looks around only without the forced view, and let go
    // early it scans.
    bool marks() const { return marks_; }
    // This squeeze belongs to the ear until it opens, wherever the hand goes: the game must not take cargo or a strap with it.
    bool has_squeeze() const { return has_squeeze_; }
    // What each hand (left, right) has to feel since the last time this was asked.
    std::array<EarTick, 2> TakeTicks() { return std::exchange(ticks_, {}); }
    // Whether the right hand came to the right side of the head since the last time this was asked.
    bool TakeScan() { return std::exchange(scan_, false); }

private:
    struct Hand {
        bool at_ear = false, waiting = false;
        bool pad = false;   // at an ear where its stick is the D-pad
        bool away = false;  // tracked and away from the spot the last time it was seen, so an arrival is a gesture
        std::uint16_t held = 0;  // the D-pad button this stick presses
    };
    std::array<Hand, 2> hands_;
    std::array<EarTick, 2> ticks_{};
    bool scan_ = false;
    void Squeeze(bool may, bool behind, std::optional<float> squeeze);
    bool marks_ = false, has_squeeze_ = false;
    bool spent_ = false;  // this squeeze is for something else, until the hand opens
    WristGlance watch_;
    MenuStick menu_ = MenuStick::Analog;
    bool watch_ready_ = false, wheel_ = false, left_needs_neutral_ = false;
    bool map_pan_ = false;  // a left stick still leaning from the analog terminal map
    bool closing_pan_ = false;  // Start has asked to leave, even before the next page update
};

}  // namespace core
