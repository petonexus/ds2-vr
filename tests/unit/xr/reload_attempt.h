// A player with a gun and a left hand that reaches for a magazine, and the game's side of both.
#pragma once

#include "xr/body_feed.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>

inline void Check(bool ok, const char* text) {
    if (!ok) {
        std::fprintf(stderr, "hand reload: %s\n", text);
        std::exit(1);
    }
}

struct Attempt {
    std::string firearm = "12", magazine = "12";
    bool reloading = false, cargo_pending = false, hand_busy = false;
    std::uint16_t reloading_model = 12;
    bool held = false, stale = false, driving = false, rifle = false, same_tick = false, swapped = false;
    int buttons = 0, presses = 0, samples = 0, shots = 0, aim_trigger = 0;
    xr::ControllerFrame controls;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};
    std::uint64_t now = 100;
    float look_down = 0;
    bool sight = true, native_aim = false, launcher = false;  // native_aim: the game's sight follows the trigger it gets
    int aimed_presses = 0;
    float look_yaw = 0;  // to the left
    // The game reads the reload input on its first frame only, and not at all while the arms still raise the gun to aim.
    int raise_ms = 0, native_reloads = 0;
    int raise_busy = 0, busy_replies = 0;  // for so many replies the raise calls the left hand busy, as in every aim of a session
    std::uint64_t aimed_since = 0;
    bool crouched = false;
    // As the arms answer: no magazine without both hands, nor in the two accepted replies after one was away. A repeated clock
    // tick of 16 ms, shorter than a display frame or not, is answered as stale.
    bool as_arms = false;
    int unoffered = 0;
    bool carries = false;  // the arms were told that the left hand has a magazine in it
    std::string extra;                  // more of the arms' answer about a gun that is ready
    std::vector<std::string> wishes;    // what the hands asked of the gun's own magazine
    std::uint64_t tick = 0, epoch = 0;  // the epoch changes when the player recentres
    bool Away() const { return !controls.pose.left.grip.tracked || !controls.pose.right.grip.tracked; }
    bool Offered() { return !Away() && (!unoffered || (--unoffered, false)); }

    bool pistol = false;  // one that loads from a magazine by hand, as the game's word on it says
    const char* Kind() const { return pistol ? R"(, "long_gun": false, "launcher": false)" : R"(, "long_gun": true)"; }

    std::string Reply(const std::string& request) {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request.starts_with("gun magazine ")) wishes.push_back(request.substr(13));
        if (request.starts_with("arms sample")) {
            carries = request.find(" magazine") != std::string::npos;
            if (stale) return R"({"ok": false, "stale": true})";
            const bool busy = hand_busy || (busy_replies > 0 && busy_replies--);
            if (reloading)
                return R"({"ok": true, "weapon": true, "aim": false, "vehicle": false, "firearm_unready": )" +
                       std::to_string(reloading_model) + R"(, "reloading": true)" +
                       (busy ? R"(, "reload_blocked": true)" : "") + "}";
            if (as_arms && !Offered()) {
                const bool gun = controls.pose.right.grip.tracked;
                return std::string(R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, )") +
                    (gun ? R"("firearm": )" + firearm + R"(, "sight": )" + (sight ? "true" : "false") + Kind()
                         : R"("firearm_unready": )" + firearm) + (gun ? extra : "") + (swapped ? R"(, "gun_changed": true)" : "") + R"(, "bare": false})";
            }
            return std::string(R"({"ok": true, "near": [false, false], "weapon": true, "aim": )") +
                (held ? "true" : "false") + R"(, "vehicle": )" + (driving ? "true" : "false") +
                (magazine.empty() ? "" : R"(, "magazine": )" + magazine) +
                (rifle ? R"(, "firearm": )" + firearm + R"(, "sight": )" + (sight ? "true" : "false") + Kind() + extra : "") +
                (launcher ? R"(, "launcher": true)" : "") +
                (swapped ? R"(, "gun_changed": true)" : "") +
                (cargo_pending ? R"(, "cargo_pending": true)" : "") +
                (busy ? R"(, "reload_blocked": true)" : "") + R"(, "bare": false})";
        }
        if (request.starts_with("pad xr sample")) {
            if (as_arms && stale) return R"({"ok": false, "stale": true})";  // the game keeps the first sample of a tick
            std::istringstream words(request);
            std::string word;
            int state = 0;
            aim_trigger = 0;
            for (int i = 1; words >> word; ++i) {
                if (i == 10) state = std::stoi(word);
                if (i == 11) aim_trigger = std::stoi(word);
                if (i == 12 && std::stoi(word) > 30) ++shots;
                if (i == 12 && controls.input.right.trigger == 0) Check(std::stoi(word) == 0, "a reload cannot pull the trigger");
            }
            if (state & core::kPadB) {
                Check(crouched || state == core::kPadB, "no other button during a gesture");
                if (!(buttons & core::kPadB)) {
                    ++presses;
                    aimed_presses += sight;
                    native_reloads += !sight || now - aimed_since >= std::uint64_t(raise_ms);
                }
                ++samples;
            }
            buttons = state;
            // At worst the game lowers the gun while its hand is away.
            if (native_aim && sight != (aim_trigger > 30 && (!as_arms || controls.pose.right.grip.tracked))) {
                sight = !sight;
                aimed_since = now;
                busy_replies = sight ? raise_busy : 0;
            }
        }
        return R"({"ok": true})";
    }

    Attempt() {
        controls.focused = true;
        controls.input.left = controls.input.right = {.active = true};
        controls.input.left.trigger = 1;
        controls.pose.left.grip = {true, true, {{}, {-.24f, 1.02f, -.1f}}};
        controls.pose.right.grip = {true, true, {{}, {.1f, 1.5f, -.42f}}};
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin");
    }

    void Move(float t, float squeeze, int dt = 20) {
        controls.pose.left.grip.pose.position = {-.24f + .28f * t, 1.02f + .32f * t, -.1f - .32f * t};
        Send(squeeze, dt);
    }

    void Send(float squeeze, int dt = 20) {
        controls.input.left.squeeze = squeeze;
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, 0};
        for (std::size_t i = 0; i < 2; ++i)
            frame.views[i].pose = {{-std::sin(look_down / 2) * std::cos(look_yaw / 2), std::cos(look_down / 2) * std::sin(look_yaw / 2),
                                    std::sin(look_down / 2) * std::sin(look_yaw / 2), std::cos(look_down / 2) * std::cos(look_yaw / 2)},
                                   {i ? .03f : -.03f, 1.7f, 0}};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        now += dt;
        frame.view_tick = same_tick ? now - dt : now;
        frame.view_epoch = epoch;
        if (as_arms) {
            frame.view_tick = now - now % 16;
            stale = std::exchange(tick, frame.view_tick) == frame.view_tick;
            if (Away()) unoffered = std::max(unoffered, 2);  // also when the lost frame itself is answered as stale
        }
        frame.display_time = static_cast<XrTime>(now * 1'000'000);
        feed.Send(frame, controls);
    }

    void Take(float start = 0, bool closed = false) {
        for (int i = 0; i < 16; ++i) Move(start, closed ? 1.f : 0.f);
        for (int i = 0; i < 6; ++i) Move(start, 1);
    }

    void Finish(float end = 1) {
        for (int i = 1; i <= 14; ++i) Move(end * i / 14, 1);
        Check(!buttons && !samples, "a closed support hand cannot reload");
        for (int i = 0; i < 24; ++i) Move(end, 0);
    }
};
