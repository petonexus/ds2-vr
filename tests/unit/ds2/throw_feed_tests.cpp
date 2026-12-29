// Follow an actual controller packet as far as the native arms parser. No OpenXR runtime.
#include "xr/body_feed.h"
#include "ds2/arm_sample_trial.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_throws.h"
#endif

namespace {
void Check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "throw feed: %s\n", why);
        std::exit(1);
    }
}
}

void PressureLoss() {
    for (int mode = 0; mode < 5; ++mode) {
        std::string packet, why;
        bool refused = false;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("arms sample ")) {
                packet = request.substr(12);
                if (refused) return std::string(R"({"ok": false, "stale": true})");
            }
            return std::string(R"({"ok": true, "id": 7})");
        });
        Check(feed.Begin(1000, 60000, why), "begin with two tracked hands");
        xr::ControllerFrame hands;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.right.grip = {true, true, {{}, {.2f, 1.3f, -.4f}}};
        hands.pose.left.grip = {true, true, {{}, {-.2f, 1.3f, -.4f}}};
        xr::StereoFrame frame{};
        frame.view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                           XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
        for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {0, 1.6f, 0}};
        const auto step = [&](unsigned tick, unsigned expected) {
            frame.view_tick = tick;
            feed.Send(frame, hands);
            const auto sample = ds2::ParseArmPacket(packet);
            Check(sample && sample->grips[0] && sample->grips[1], "a lost binding does not erase a valid pose");
            Check(sample->paused == expected, "a disconnected pressure cannot be mistaken for opening the hand");
        };
        auto& right = hands.input.right;
        if (mode == 1) right.squeeze_inactive = true;  // trigger-only controller
        step(1000, 0);
        if (mode == 1) right.trigger = 1;
        else right.squeeze = 1;
        step(1010, 0);
        right.squeeze = right.trigger = 0;
        if (mode == 1) right.trigger_inactive = true;
        else if (mode == 2) right.active = false;
        else if (mode == 3) feed.Hold(true);
        else right.squeeze_inactive = true;
        const unsigned both = mode == 3 ? 3u : 2u;
        refused = mode == 4;
        step(refused ? 1010 : 1020, both);
        if (!refused) step(1030, both);
        feed.Hold(false);
        right.active = true;
        right.squeeze_inactive = mode == 1;
        right.trigger_inactive = false;
        step(1040, refused ? both : 0);
        refused = false;
        step(1050, mode == 4 ? both : 0);
        step(1060, 0);
    }
}

// The fingers open on the way and the pressure crosses the edge again before it settles.
void HoveringPressure() {
    for (const bool trigger : {false, true}) {
        std::string packet, why;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("arms sample ")) packet = request.substr(12);
            return std::string(R"({"ok": true, "id": 7})");
        });
        Check(feed.Begin(1000, 60000, why), "begin a slow opening");
        xr::ControllerFrame hands;
        hands.focused = hands.input.right.active = true;
        xr::StereoFrame frame{};
        frame.view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                           XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
        for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {0, 1.6f, 0}};
        const float pressure[]{1, 1, 1, 1, 1, .6f, .38f, .43f, .39f, .45f, .1f, .8f};
        for (int i = 0; i < 12; ++i) {
            frame.view_tick = 1000 + i * 10;
            hands.pose.right.grip = {true, true, {{}, {.25f, 1.2f, -.3f - i * .03f}}};
            (trigger ? hands.input.right.trigger : hands.input.right.squeeze) = pressure[i];
            feed.Send(frame, hands);
            const auto sample = ds2::ParseArmPacket(packet);
            Check(sample.has_value(), "a slow opening sends valid packets");
            const auto& swing = sample->swings[1];
            if (i < 6 || i == 11) Check(!swing, "a squeezed hand throws nothing");
            else Check(swing && swing->tick == 1060 && core::Length(swing->velocity - core::Vec3{0, 0, -3}) < .01f,
                       "the first opening keeps its speed until a new squeeze");
        }
    }
}

#ifdef DS2VR_WITH_REPLAYS
// His own throws, from the controller to the game's side: the arm was faster than the 6 m/s that a piece used to get at most.
void HisThrows() {
    for (const auto& thrown : recorded::kThrows) {
        std::string packet, why;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("arms sample ")) packet = request.substr(12);
            return std::string(R"({"ok": true, "id": 7})");
        });
        Check(feed.Begin(1000, 60000, why), "begin a recorded throw");
        xr::ControllerFrame hands;
        hands.focused = hands.input.right.active = true;
        xr::StereoFrame frame{};
        frame.view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                           XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
        for (std::size_t i = 0; i < thrown.size(); ++i) {
            frame.view_tick = 2000 + thrown[i].ms;
            const auto &head = thrown[i].head, &hand = thrown[i].hand;
            for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {head.x, head.y, head.z}};
            hands.pose.right.grip = {true, true, {{}, {hand.x, hand.y, hand.z}}};
            hands.input.right.squeeze = i < recorded::kOpening ? 1.f : 0.f;
            feed.Send(frame, hands);
            const auto sample = ds2::ParseArmPacket(packet);
            Check(sample.has_value(), "the game's side takes a throw as fast as his arm");
            Check(sample->swings[1].has_value() == (i >= recorded::kOpening), "from the sample with the open grip on");
            if (i >= recorded::kOpening) Check(sample->swings[1]->tick == 2000 && core::Length(sample->swings[1]->velocity) > 6.4f, "at his speed");
        }
    }
}
#endif

int main() {
    PressureLoss();
#ifdef DS2VR_WITH_REPLAYS
    HisThrows();
#endif
    HoveringPressure();
    bool expected_swings = true;
    for (int mode = 0; mode <= 8; ++mode) {
        std::string packet, why;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("arms sample ")) packet = request.substr(12);
            return std::string(R"({"ok": true, "id": 7})");
        });
        Check(feed.Begin(1000, 60000, why), "begin");
        xr::ControllerFrame hands;
        hands.focused = true;
        hands.input.right.active = true;
        xr::StereoFrame frame{};
        frame.view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                           XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
        for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {0, 1.6f, 0}};
        for (int i = 0; i <= 6; ++i) {
            frame.view_tick = 1000 + i * 20;
            hands.pose.right.grip = {true, true, {{}, {0.25f, 1.2f, -0.3f - i * 0.06f}}};
            if (mode == 8 && i > 4) {  // the arm brakes and pulls the hand round to the side
                auto& palm = hands.pose.right.grip.pose.position;
                palm.z = -.54f;
                palm.x += (i - 4) * .05f;
            }
            if (mode == 6) {
                // Getting up with the elbow fixed does not swing the piece out of the hand.
                for (auto& view : frame.views) view.pose.position.y = 1.6f + .04f * i;
                auto& palm = hands.pose.right.grip.pose.position;
                palm.y = 1.2f + .04f * i;
                palm.z = -.3f;
            }
            if (mode == 7) hands.input.right.secondary = i == 6;  // native melee and grip release on the same tick
            const float half_twist = .06f * i;
            hands.pose.right.grip.pose.orientation = {0, std::sin(half_twist), 0, std::cos(half_twist)};
            hands.input.right.squeeze = i < 6 ? 1.0f : 0.0f;
            if (i == 5) {
                if (mode == 1) ++frame.view_epoch;
                if (mode == 2) feed.Hold(true);
                if (mode == 3) hands.input.right.stick_x = 1;
                if (mode == 4) hands.pose.right.grip.tracked = false;
                if (mode == 5) hands.focused = false;
            }
            if (i == 6) {
                feed.Hold(false);
                hands.focused = true;
                hands.input.right.stick_x = 0;
            }
            feed.Send(frame, hands);
        }
        const bool threw = packet.find(" swing ") != std::string::npos;
        const bool expected = mode == 0 || mode == 8;
        if (threw != expected) std::fprintf(stderr, "mode %d sent swing=%d\n", mode, threw);
        expected_swings &= threw == expected;
        Check(ds2::ParseArmPacket(packet).has_value(), "the arm packet remains valid");
        if (mode == 8) {
            const auto release = ds2::ParseArmPacket(packet)->swings[1];
            Check(release && release->tick == 1120 && core::Length(release->velocity - core::Vec3{0, 0, -3}) < .01f,
                  "a curved throw carries the way and the speed of its fastest stretch");
        }
        if (!mode) {
            Check(packet.find(" spin lost ") != std::string::npos, "a translated wrist turn retains its angular velocity");
            const auto swing = ds2::ParseArmPacket(packet)->swings[1];
            Check(swing && core::Length(swing->spin - core::Vec3{0, 6, 0}) < .01f, "the packet preserves the angular axis and speed");
            const auto old = packet.substr(0, packet.find(" spin"));
            Check(ds2::ParseArmPacket(old).has_value(), "a legacy linear swing remains valid");
            Check(!ds2::ParseArmPacket(old + " spin 0 6 0 lost"), "no spin may attach to the other hand");
            Check(!ds2::ParseArmPacket(old + " spin lost 0 inf 0"), "reject a nonfinite spin");
            Check(!ds2::ParseArmPacket(packet + " bad"), "extra data after the swing is rejected");
            feed.Hold(true);
            frame.view_tick += 20;
            feed.Send(frame, hands);
            Check(packet.find(" swing ") == std::string::npos, "opening the panel cancels a pending throw");
        }
    }
    Check(expected_swings, "only a continuous physical swing reaches the game");
}
