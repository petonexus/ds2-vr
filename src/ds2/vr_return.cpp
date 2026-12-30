// What still keeps the headset on the flat screen, for the status, and the way out when the game's pictures stop there.
#include "ds2/vr_session.h"

#include <chrono>
#include <utility>

#include "render/frame_ring.h"

namespace ds2 {
namespace {

bool Has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

const char* Name(Drawn drawn) {
    switch (drawn) {
    case Drawn::Flat: return "no pair for half a second";
    case Drawn::Pair: return "whole pairs, none handed over";
    case Drawn::Changing: return "a change that does not end";
    }
    return "";
}

}  // namespace

std::uint64_t VrSession::Pictures() const {
    const auto ring = ring_.load();
    return ring ? ring->pushed() : 0;
}

bool VrSession::WatchReturn(ScreenHold hold, std::uint64_t now, bool& stopped) {
    stopped = back_.Stopped(hold.head, hold.screen, Pictures(), now);
    const auto page = page_.Look(hold.head, now, [this] { return ports_.drawn && ports_.drawn(); });
    if (page != PageWatch::Say::Nothing && ports_.log)
        ports_.log((page == PageWatch::Say::Stays ? "VR: a page of the game's menus is still drawn behind first person. Menus: " :
                                                    "VR: the page behind first person is gone. Menus: ") + ports_.left());
    if (!ports_.exploring()) {
        hold.game = ports_.screen ? ports_.screen() : "the game is not in exploration";
        SayAway(now, true);
    }
    hold.still_ms = back_.Still(now);
    hold.drawing = Name(ports_.showing(now));
    if (stopped && ports_.log) {
        // The counters tell a game that stopped presenting from pictures that were presented and not handed over.
        ports_.log("VR: no pictures on the way back, first person waits. Renderer: " + std::string(hold.drawing) +
                   ". Presents: " + ports_.ask("present"));
        ports_.log("VR: views on the way back: " + ports_.ask("view") + " " + ports_.ask("view pair"));
    }
    if (asked_.valid() && asked_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) away_.Answer(asked_.get());
    const bool again = away_.NoMenu(ports_.exploring() && hold.released && !hold.resting, Pictures(), now, hold.start_at);
    const std::lock_guard lock(report_);
    hold.pair = pair_;
    screen_ = ScreenReason(hold);
    return again;
}

// The game takes first person back a moment before it opens a menu, so the session waits before it asks again (AwayWatch).
// When no menu follows, that wait is all the player sees of it: a jump to third person and back. The log tells the two apart.
void VrSession::SayAway(std::uint64_t now, bool menu) {
    const auto since = std::exchange(interrupted_at_, 0);
    if (since && ports_.log) ports_.log((menu ? "VR: a menu or a scene followed " : "VR: no menu followed, first person was away for ") +
                                        std::to_string(now - since) + (menu ? " ms after the interruption" : " ms"));
}

// With what the game's menus still hold: a page left over the picture shows on the flat screen and not in the eyes.
void VrSession::SayFirstPerson(bool first, bool exploring) {
    const auto now = GetTickCount64();
    away_.End();
    if (!first && exploring) interrupted_at_ = now;
    else SayAway(now, false);
    std::string menus = ports_.left ? ports_.left() : std::string{};
    if (!menus.empty()) menus = ". Menus: " + menus;
    if (first || !exploring) {
        if (ports_.log) ports_.log((first ? "VR: first person ready" : "VR: first person released outside world") + menus);
        return;
    }
    if (asked_.valid()) {  // the last question still waits: its answer is not for this time
        if (ports_.log) ports_.log("VR: first person interrupted in world again" + menus);
        return;
    }
    away_.Begin(Pictures(), now);
    // The menu button gives first person back on purpose, before the game sees the press. Everything else is the game's own.
    // The camera answers on a frame of the game's, or after 750 ms without one: never in the way of the headset's.
    asked_ = std::async(std::launch::async, [ask = ports_.ask, log = ports_.log, menus] {
        const auto camera = ask("viewpoint status");
        const bool answered = Has(camera, "\"ok\": true"), ours = answered && Has(camera, "\"owned\": true");
        const bool given = answered && !ours && Has(camera, "\"lost\": false");
        if (log) log(std::string("VR: first person interrupted in world, ") +
                     (ours ? "the camera is still ours" : given ? "given back for the menu button" :
                      answered ? "the game took the camera" : "the camera did not answer") + menus);
        return !ours && !given;
    });
}

}  // namespace ds2
