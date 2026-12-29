// A seated or walking player whose arms reports are given by the test, one sample of 16 ms at a time.
#pragma once

#include "xr/body_feed.h"

#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

namespace {

int failures = 0;
constexpr auto unknown_ride = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": true, "bare": false})";
constexpr auto coffin = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": true, "board": true, "bare": false})";
constexpr auto riding = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": true, "board": false, "bare": false})";
constexpr auto truck = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "truck": true, "truck_handle": [0.27,-0.76,-0.25], "bare": false})";
constexpr auto motorcycle = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "motorcycle": true, "bare": false})";
constexpr auto walking = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "bare": true})";
constexpr auto aiming = R"({"ok": true, "near": [false, false], "weapon": true, "aim": true, "vehicle": false, "bare": false})";

struct Player {
    xr::ControllerFrame hands{};
    std::uint64_t tick = 100;
    std::string report, pad, head, arms;
    float lean = 0, depth = 0;
    bool head_seen = true;
    xr::BodyFeed feed{[this](const std::string& request) -> std::string {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request.starts_with("arms sample")) {
            arms = request;
            return report;
        }
        if (request.starts_with("pad xr sample")) pad = request;
        if (request.starts_with("head sample")) head = request;
        return R"({"ok": true})";
    }};

    explicit Player(const char* initial) {
        hands.focused = true;
        hands.input.left = hands.input.right = {.active = true};
        hands.pose.left.grip = {true, true, {{}, {-.20f, 1.35f, -.40f}}};
        hands.pose.right.grip = {true, true, {{}, {.20f, 1.35f, -.40f}}};
        std::string why;
        if (!feed.Begin(tick, 60000, why)) ++failures;
        Step(initial, "0 0 0 0");
    }

    void Support() {
        hands.pose.left.grip.pose.position.x = .10f;
        hands.input.left.squeeze = 1;
        Step(aiming, "0 0 0 0");
        Step(aiming, "0 0 0 0 0 255 0");
    }

    void Send(const char* action) {
        tick += 16;
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, static_cast<XrTime>(tick * 1'000'000)};
        for (std::size_t i = 0; i < 2; ++i)
            frame.views[i].pose = {{0, 0, 0, 1}, {lean + (i ? .03f : -.03f), 1.7f, depth}};
        if (head_seen)
            frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        frame.view_tick = frame.view_serial = tick;
        report = action;
        pad.clear();
        head.clear();
        feed.Send(frame, hands);
    }

    void Step(const char* action, const char* axes) {
        Send(action);
        const auto expected = "pad xr sample 3 " + std::to_string(tick) + " " + axes;
        if (pad != expected) {
            std::fprintf(stderr, "vehicle: %s expected [%s], got [%s]\n", action, expected.c_str(), pad.c_str());
            ++failures;
        }
    }
};

}  // namespace
