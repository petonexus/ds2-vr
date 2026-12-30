// The aim of a rifle with a scope, once there is nothing left to fire.
#include "body_fixture.h"
#include "../magazine_models.h"

namespace {

// He keeps the grip of an empty sniper rifle closed and reaches for the belt. The circle would hide both.
void EmptyScope(std::uint16_t model) {
    Game game;
    game.armed = true;
    const auto gun = R"(, "firearm": )" + std::to_string(model);
    const auto unready = R"(, "firearm_unready": )" + std::to_string(model);
    const auto aimed = gun + R"(, "sight": true)";
    game.firearm = aimed;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin with a sniper rifle");
    const auto aims = [&](std::uint64_t tick) {
        game.requests.clear();
        Check(feed.Send(Frame(tick), hands), "take the current tracked control sample");
        return Sent(game, "pad xr").ends_with(" 0 255 0");
    };
    aims(100);
    hands.input.right.squeeze = 1;
    Check(aims(116) && aims(132) && !feed.gun_lowered(), "the grip aims it");
    game.firearm = aimed + R"(, "scope_empty": true)";
    Check(!aims(148) && !aims(164) && feed.gun_lowered(), "empty, it comes down although the grip is held");
    game.firearm = unready + R"(, "reloading": true)";
    Check(!aims(180) && feed.gun_lowered(), "and stays down while it is reloaded");
    game.firearm = gun + R"(, "sight": false)";
    Check(!aims(196) && !aims(212) && !feed.gun_lowered(), "the old squeeze does not aim the full one");
    hands.input.right.squeeze = 0;
    aims(228);
    hands.input.right.squeeze = 1;
    Check(aims(244), "a new one does");
    game.firearm = unready;
    aims(260);
    Check(!feed.gun_lowered(), "a frame without the hand is no reload");
    for (std::uint64_t tick = 276; tick < 700; tick += 16) aims(tick);
    Check(feed.gun_lowered(), "but a gun that stays unready hides nothing");
}

}  // namespace

int main() {
    for (const auto model : magazine_models::ids) if (magazine_models::Scoped(model)) EmptyScope(model);
}
