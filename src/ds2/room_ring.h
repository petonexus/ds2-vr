// The ring terminal at a place of the player's room, in the headset (core/ring_look.h). The game asks for a prompt of its own for it in
// each frame. At a place seen in first person the mod keeps that one out of the game's picture and shows its own beside the ring.
//
// The game takes the button only while that prompt of its own stands (`0xED9B30`; run S067, where nothing opened). So it is
// let through from the moment that somebody begins to ask for the terminal until the press has had its time.
//
// It is known by the button that the game draws in it: the pad's menu button, tapped. The action behind that button is noted as the
// game lays the prompt out, so a prompt for anything else there is never touched.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/ring_look.h"
#include "ds2/room_view.h"
#include "xr/session.h"
#include "xr/touch_input.h"

namespace ds2 {

// The game lays a prompt out with this button of the pad for this action (EDSFunction). On the game's thread.
void NoteRoomPrompt(int button, bool hold, int action) noexcept;
void RetireRoomPrompt() noexcept;
// Whether this request of the game is the one for the terminal at a place that is seen in first person, and nobody asks for the
// terminal now, so that it is left out.
bool TakesRoomPrompt(const void* request, std::uint64_t now) noexcept;
// Whether the game has asked for it a moment ago, so its menu button would open the terminal.
bool RingOffered(std::uint64_t now) noexcept;

class RingHint {
public:
    // Once per frame of the headset, before the panel takes the menu button. `touched`: a finger on the watch asks for the game's menu,
    // which it gives back. That and the menu button have the game's prompt there before the press.
    bool Touched(const xr::StereoFrame& frame, const xr::ControllerFrame& controllers, bool touched, bool panel_open);
    // Where the words stand while he looks at the ring.
    const std::optional<core::PanelPlane>& card() const { return card_; }

private:
    core::RingLook look_;
    std::optional<core::PanelPlane> card_;
    bool menu_down_ = false, asks_ = false;  // the menu button, and whether that press may be for the game
};

// For the status: the action that the terminal is known by, whether it is offered, the words shown, and how often a finger asked for it.
std::string RingReport();

}  // namespace ds2
