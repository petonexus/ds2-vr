#pragma once

// The in-game session drives the game's three leases, in one thread and without a pipe.
#include "xr/body_feed.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

namespace {

void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "body feed: %.*s\n", static_cast<int>(why.size()), why.data());
    std::exit(1);
}

struct Game {
    std::vector<std::string> requests;
    std::string refused;  // the command whose begin fails
    bool first_person = false, menu_open = false;
    std::string ended;    // the command whose samples the game no longer takes
    std::string nearby = "[false, false]";  // the hands near a free piece of cargo
    bool armed = false;                     // whether a weapon is out
    std::optional<bool> vehicle = false;     // absent while the player action is unknown
    bool wheeled = false;                   // a fresh camera that confirms use of the virtual wheel
    bool empty_hands = false;
    int strap_replies = 0;                  // replies that still say a hand is on a strap, as with a finger on the trigger
    bool unstable = false;
    bool reject_pad = false;
    bool silent = false;                    // a reply to an arms sample that says nothing (stale)
    bool aimed = false;                     // whether the left hand holds the gun
    std::string firearm;                    // fresh on-foot firearm report, if any
    std::optional<bool> crouched;  // what the game says of the player's crouch in its reply to a head, if anything

    std::string Reply(const std::string& request) {
        requests.push_back(request);
        if (!refused.empty() && request.starts_with(refused + " begin")) return R"({"ok": false, "why": "busy"})";
        if (!ended.empty() && request.starts_with(ended + " sample")) return R"({"ok": false, "expired": true})";
        if (request == "viewpoint on" && menu_open) return R"({"ok": false, "owned": false})";
        if (request == "viewpoint status") return first_person ? R"({"ok": true, "owned": true})" : R"({"ok": true, "owned": false})";
        if (reject_pad && request.starts_with("pad xr sample")) return R"({"ok": false, "why": "stale"})";
        if (request.starts_with("pad xr begin")) return R"({"ok": true, "id": 5})";
        if (request.starts_with("head begin")) return R"({"ok": true, "id": 6, "why": ""})";
        if (request.starts_with("arms begin")) return R"({"ok": true, "id": 7})";
        if (request.starts_with("arms sample")) {
            if (silent) return R"({"ok": false, "stale": true})";
            return R"({"ok": true, "near": )" + nearby + R"(, "weapon": )" + (armed ? "true" : "false") + R"(, "aim": )" + (aimed ? "true" : "false") +
                   (vehicle ? (*vehicle ? R"(, "vehicle": true)" : R"(, "vehicle": false)") : "") +
                   (wheeled ? R"(, "board": false)" : "") + firearm +
                   (unstable ? R"(, "unstable": true)" : "") +
                   (strap_replies > 0 ? (--strap_replies, R"(, "hands": ["strap", "free"])") : empty_hands ? R"(, "bare": true)" : "") + "}";
        }
        if (request.starts_with("head sample") && crouched) return std::string(R"({"ok": true, "crouched": )") + (*crouched ? "true" : "false") + "}";
        return R"({"ok": true})";
    }
    xr::BodyFeed::Ask Ask() { return [this](const std::string& request) { return Reply(request); }; }
};

xr::StereoFrame Frame(std::uint64_t tick, float yaw_sine = 0) {
    xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, 0};
    for (std::size_t eye = 0; eye < 2; ++eye) {
        frame.views[eye].pose = {{0, yaw_sine, 0, std::sqrt(1 - yaw_sine * yaw_sine)}, {eye == 0 ? -0.03f : 0.03f, 1.7f, 0}};
    }
    frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                       XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
    frame.view_tick = tick;
    frame.view_serial = tick / 10;  // a head of its own for each frame
    return frame;
}

std::string Sent(const Game& game, std::string_view command) {
    const auto found = std::find_if(game.requests.rbegin(), game.requests.rend(), [&](const std::string& request) {
        return request.starts_with(std::string(command) + " sample");
    });
    return found == game.requests.rend() ? "" : *found;
}

// The buttons that the last pad sample holds.
int Buttons(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    for (int count = 1; words >> word; ++count) {
        if (count == 10) return std::stoi(word);
    }
    return 0;
}

// The two triggers that the last pad sample holds, left then right.
std::pair<int, int> Triggers(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    std::pair<int, int> triggers;
    for (int count = 1; words >> word; ++count) {
        if (count == 11) triggers.first = std::stoi(word);
        if (count == 12) triggers.second = std::stoi(word);
    }
    return triggers;
}

}  // namespace
