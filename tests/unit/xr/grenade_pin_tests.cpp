// The pin is a gesture before the usual immersive throw. Only that throw may ask the game for a grenade.
#include "native_grenade.h"

#include <cmath>
#include <sstream>

namespace {

constexpr auto kPin = R"(, "grenade_pin": true)";

void Equip(Session& s, float apart = .22f) {
    s.extra = kPin;
    s.hands.input.left.active = true;
    auto at = s.hands.pose.right.grip.pose.position;
    at.x -= apart;
    s.hands.pose.left.grip = {true, true, {{}, at}};
    s.hands.input.left.squeeze = 0;
    s.For(100);
    s.hands.input.right.squeeze = .9f;
    s.For(300);
    s.feed.TakeTicks();
}

void Pull(Session& s, bool right_only = false) {
    s.hands.input.left.squeeze = .9f;
    s.For(50);
    int clicks = 0;
    for (int i = 0; i < 6; ++i) {
        if (right_only) s.hands.pose.right.grip.pose.position.x += .023f;
        else s.hands.pose.left.grip.pose.position.x -= .023f;
        s.Step();
        if (s.feed.TakeTicks().left.Any()) ++clicks;
        Check(!s.fired, s.Where("a pull alone cannot use an item"));
    }
    Check(clicks == (right_only ? 0 : 1), s.Where("one click on the pulling hand"));
    s.hands.input.left.squeeze = 0;
    s.For(100);
}

void WithoutPin() {
    Session s(true, 72, 32);
    Equip(s);
    s.Swing();
    Check(!s.native.opened, "opening without the pin sends no swing");
    s.For(1500);
    Check(!s.fired && !s.native.created, "a closed pin keeps the grenade");
}

void TwoThrows() {
    for (int fps : {30, 72, 120}) {
        Session s(true, fps, 32);
        for (int i = 1; i <= 2; ++i) {
            s.fired = 0;
            Equip(s);
            Pull(s);
            s.Swing();
            Check(s.native.opened, s.Where("the unlocked release delivers its velocity"));
            const auto request = Sent(s.game, "arms");
            const auto at = request.find(" swing lost ");
            Check(at != request.npos, s.Where("the velocity belongs to the right hand"));
            std::istringstream stream(request.substr(at + 12));
            std::uint64_t tick = 0;
            core::Vec3 speed{};
            stream >> tick >> speed.x >> speed.y >> speed.z;
            Check(tick == s.Now() && std::abs(speed.z + 2.5f) < .15f && std::abs(speed.x) < .01f,
                  s.Where("the left pull changes neither the direction nor the speed of a 2.5 m/s throw"));
            s.For(1500);
            Check(s.native.created == i && !s.native.put_away && !s.native.cancelled, s.Where("one item for one accepted throw"));
            s.fired = 0;
            if (i == 2) {  // the arm report after the last real item left the hand
                s.known = s.game.armed = false;
                s.extra = R"(, "grenades_spent": true)";
                s.For(100);
            }
            s.Swing();
            s.For(1500);
            Check(!s.fired && s.native.created == i, s.Where("a second release cannot reuse the pin"));
        }
    }
}

void Cancel() {
    for (int reason = 0; reason < 9; ++reason) {
        Session s(true, 72, 32);
        Equip(s);
        Pull(s);
        switch (reason) {
            case 0: s.hands.input.right.squeeze = 0; break;  // set down with no swing
            case 1: s.feed.Hold(true); break;
            case 2: s.hands.pose.left.grip.tracked = false; break;
            case 3: s.hands.pose.right.grip.tracked = false; break;
            case 4: s.known = false; s.game.armed = false; break;
            case 5: s.extra += R"(, "grenade_changed": true)"; break;
            case 6: s.hands.input.left.squeeze_inactive = true; break;
            case 7: s.clock += 120; break;
            case 8: s.feed.OnMenu(core::MenuStick::List); break;
        }
        s.Step();
        s.feed.Hold(false);
        if (reason == 8) {
            s.feed.OnMenu(core::MenuStick::Analog);
            s.feed.Return(s.Now());
        }
        s.hands.pose.left.grip.tracked = s.hands.pose.right.grip.tracked = true;
        s.known = s.game.armed = true;
        s.extra = kPin;
        s.hands.input.left.squeeze_inactive = false;
        s.For(100);
        s.Swing();
        s.For(1500);
        Check(!s.native.created && !s.fired, s.Where("cancellation disarms the next swing " + std::to_string(reason)));
    }
}

void Misses() {
    for (float apart : {.08f, .22f, .40f}) {
        Session s(true, 72, 32);
        Equip(s, apart);
        if (apart == .22f) Pull(s, true);
        else {
            s.hands.input.left.squeeze = .9f;
            s.For(100);
            for (int i = 0; i < 12; ++i) {
                s.hands.pose.left.grip.pose.position.x -= .02f;
                s.Step();
                Check(!s.feed.TakeTicks().left.Any(), s.Where("closing too close or too far cannot grab the pin"));
            }
        }
        s.Swing();
        s.For(1500);
        Check(!s.native.created && !s.fired, s.Where("an unsafe grip or moving the grenade cannot pull the pin"));
    }
}

void OtherModes() {
    Session ordinary(false, 72, 32);
    Equip(ordinary);
    ordinary.hands.input.right.trigger = 1;
    ordinary.For(140);
    ordinary.hands.input.right.trigger = 0;
    ordinary.For(1500);
    Check(ordinary.native.created == 1, ordinary.Where("standard throws stay on the trigger"));
    Session disabled(true, 72, 32);
    disabled.Swing();
    disabled.For(1500);
    Check(disabled.native.created == 1, disabled.Where("no pin requested leaves the original one-handed throw intact"));
}

}  // namespace

int main() {
    WithoutPin();
    TwoThrows();
    Cancel();
    Misses();
    OtherModes();
}
