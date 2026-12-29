// What the headset shows of his cargo beside the game's own menu: the label on a box before his eyes (issue 140), and the list of
// all that he carries, by the hand low behind his back (issue 148), or of what lies on the vehicle, by the hand at its bed (issue 156).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/cargo_facts.h"
#include "core/cargo_label.h"
#include "core/cargo_list.h"
#include "core/eyes.h"
#include "core/load_shove.h"
#include "core/panel_place.h"
#include "core/rumble.h"
#include "core/vehicle_bed.h"
#include "render/panel_ui.h"
#include "xr/body_feed.h"
#include "xr/session.h"
#include "xr/touch_input.h"

namespace ds2 {

// For the status: how many frames showed the label and the list in the headset, and the lit row, the first being 0.
inline std::atomic<std::uint64_t> g_cargo_label_frames = 0, g_cargo_list_frames = 0;
inline std::atomic<unsigned> g_cargo_list_row = 0;
inline std::atomic<core::CargoNote> g_cargo_list_note = core::CargoNote::None;  // what stands under its rows, while it is on view
inline constexpr std::array kCargoNotes{"none", "no_fit", "settled", "in_order", "not_settled"};

class CargoView {
public:
    // Once per frame, after the watch and the wheel and before the controls go to the game: while the list is open the right stick
    // is taken out of them. `world` is that he is in the world with no menu or panel over it. `hands` is that neither the watch,
    // the wheel nor a scope has the hands or the view.
    void Follow(const xr::StereoFrame& frame, xr::ControllerFrame& controllers, const xr::BodyFeed& body, bool world, bool hands);
    bool owns_stick() const { return stick_.owns(); }
    bool list() const { return hand_.open() || bed_.open(); }
    // The list is on view: open, or closed a moment ago with what became of the load written in it.
    bool list_shown() const { return list() || note_alone_; }
    bool label() const { return card_.has_value(); }
    // Each lays out its picture in the panel's own place, says its size in pixels, and returns where it stands.
    core::PanelPlane DrawList(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const;
    core::PanelPlane DrawLabel(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const;
    core::Tick TakeTick() { return std::exchange(tick_, {}); }  // for the right hand

private:
    void FollowLabel(std::uint64_t now, std::uint64_t tick, const core::Pose& head, const xr::BodyFeed& body, bool may);
    void FollowList(std::uint64_t now, std::uint64_t tick, const core::EyePair& eyes, xr::ControllerFrame& controllers,
                    const xr::BodyFeed& body, bool may);

    std::uint64_t epoch_ = 0;
    core::CargoLabel label_;
    std::optional<core::PanelPlane> card_;
    core::CargoFacts facts_;
    std::optional<core::CargoGoal> goal_;
    core::CargoListHand hand_;
    core::BedListHand bed_;
    core::ListStick stick_;
    core::LoadShove shove_;    // from below, with the list open (issue 158)
    std::optional<core::CargoPage> page_;
    unsigned lit_ = 0;         // of all the pieces, not of the page
    core::CargoNote note_ = core::CargoNote::None;  // what is written under the pieces
    std::uint64_t noted_ = 0, listed_ = 0;          // since when, and when the list was last open
    bool note_alone_ = false;
    core::PanelPlane board_{};
    core::Tick tick_{};
};

}  // namespace ds2
