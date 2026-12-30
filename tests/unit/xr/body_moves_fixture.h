#pragma once

#include "body_fixture.h"

#include <array>
#include <cmath>
#include <string>

namespace {

struct Rig {
    Game game;
    std::string uses = R"("free", "free")", more = R"(, "backpack": true)";
    std::string fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
    std::string canteen = R"({"ok": true, "fresh": false})";
    int looks = 0, drinks = 0;  // how often the game was asked where the canteen is, and to drink from it
    std::string noted;          // what the mod said of the canteen for the log
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) return fists;
        if (request.starts_with("drink note ")) return noted += request.substr(11) + ";", std::string(R"({"ok": true})");
        if (request.starts_with("drink")) return ++(request == "drink ask" ? drinks : looks), canteen;
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        return R"({"ok": true, "near": )" + game.nearby + R"(, "weapon": )" + (game.armed ? "true" : "false") +
               R"(, "aim": false, "vehicle": )" + (game.vehicle.value_or(false) ? "true" : "false") + more + R"(, "hands": [)" + uses + "]}";
    }};
    xr::ControllerFrame c;
    core::Vec3 head{0, 1.7f, 0};
    float pitch = 0;
    std::array<core::Pose, 2> grips{};
    std::uint64_t tick = 100;
    int all = 0;                       // every button since the last Clear
    std::pair<int, int> triggers{};    // of the last frame
    std::array<int, 2> pulled{};       // the most that each trigger was pulled since the last Clear
    int stick = 0;                     // the left stick's furthest push to a side since then

    Rig() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true, .thumb_known = true};
        Lower();
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad for the gestures");
        Run(600);
        Check(!all && triggers == std::pair{0, 0}, "arms that hang press nothing");
    }
    xr::HandInput& Input(std::size_t side) { return side ? c.input.right : c.input.left; }
    // Out to the hand's own side, up from the eyes, and ahead.
    void Put(std::size_t side, float out, float up, float ahead, core::Quat turned = {}) {
        grips[side] = {turned, head + core::Vec3{side ? out : -out, up, -ahead}};
    }
    void Lower() { for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0); }
    void Close(std::size_t side, float squeeze, float trigger = 0) { Input(side).squeeze = squeeze, Input(side).trigger = trigger; }
    void Clear() { all = stick = 0, pulled = {}; }
    void Frame1(bool cargo_list = false) {
        game.requests.clear();
        auto frame = Frame(tick += 11);
        for (std::size_t eye = 0; eye < 2; ++eye)
            frame.views[eye].pose = {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, {head.x + (eye ? .03f : -.03f), head.y, head.z}};
        for (std::size_t side = 0; side < 2; ++side) (side ? c.pose.right : c.pose.left).grip = {true, true, grips[side]};
        feed.Send(frame, c, !cargo_list, cargo_list);
        all |= Buttons(game);
        triggers = Triggers(game);
        pulled = {std::max(pulled[0], triggers.first), std::max(pulled[1], triggers.second)};
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        for (int count = 1; words >> word; ++count)
            if (count == 6 && std::abs(std::stoi(word)) > std::abs(stick)) stick = std::stoi(word);
    }
    void Run(unsigned ms) { for (unsigned t = 0; t < ms; t += 11) Frame1(); }
    // Takes the head and both hands along by `way` in `ms`.
    void Carry(core::Vec3 way, unsigned ms) {
        const unsigned frames = ms / 11;
        for (unsigned i = 0; i < frames; ++i) {
            const auto part = way * (1.f / static_cast<float>(frames));
            head = head + part;
            for (auto& grip : grips) grip.position = grip.position + part;
            Frame1();
        }
    }
};

}  // namespace
