// What an arm sample answers about the grenade, read by the controls that wait for it.
#include "ds2/grenade_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "core/body_request.h"
#include "core/grenade_state.h"
#include "xr/grenade_grip.h"

namespace {

void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "grenade reply: %.*s\n", static_cast<int>(why.size()), why.data());
    std::exit(1);
}

std::string Reply(std::uint8_t state, std::uint64_t now) {
    core::Json reply;
    reply.Add("ok", true).Add("weapon", true).Add("vehicle", false);
    ds2::FollowGrenade(reply, 0x1000, {0x2000, state, 78}, now, {}, {});
    return reply.Text();
}

void EveryStateIsNamed() {
    for (std::uint8_t state = 2; state <= 6; ++state) {
        const auto text = Reply(state, 100);
        Check(core::GrenadeInHand(state) && core::ReadyGrenade(text) == 78, text);
        Check((text.find("\"grenade_aimed\": true") != text.npos) == (state == 4), text);
        Check((text.find("\"grenade_throwing\": true") != text.npos) == (state == 5 || state == 6), text);
        Check(text.find("\"grenade_swing\": false") != text.npos, "no hand has thrown: " + text);
    }
}

void TheControlsFollowIt() {
    xr::GrenadeGrip grip;
    xr::HandInput hand;
    std::uint64_t now = 1000;
    const auto triggers = [&](std::uint8_t state, float squeeze, std::uint8_t trigger) {
        core::PadSample pad{.time = now};
        pad.keys.right_trigger = trigger;
        hand.squeeze = squeeze;
        grip.Apply(Reply(state, now), hand, true, false, pad);
        now += 32;
        return pad.keys.left_trigger * 1000 + pad.keys.right_trigger;
    };
    Check(triggers(2, 0, 0) == 0 && triggers(2, 1, 0) == 255000 && triggers(4, 1, 0) == 255000, "the grip aims");
    Check(triggers(4, 1, 255) == 255255, "the trigger fires");
    Check(triggers(5, 1, 255) == 255000, "the game has it");
    for (int i = 0; i < 12; ++i) Check(triggers(6, 0, 0) == 255000, "the aim stays while the grenade leaves the hand");
    for (int i = 0; i < 4; ++i) triggers(2, 0, 0);
    Check(!grip.Throwing() && triggers(2, 0, 0) == 0, "and ends with the throw");
}

}  // namespace

int main() {
    EveryStateIsNamed();
    TheControlsFollowIt();
}
