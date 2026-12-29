// Issue 143: the hand that threw the boomerang waits for it with nothing in it, feels it come back, and holds it if it is closed.
#include "native_grenade.h"

#include <algorithm>

namespace {

using Triggered = std::pair<int, int>;
constexpr auto kAway = ", \"grenade_away\": true", kBack = ", \"grenade_back\": true";

void IntoTheAir(Session& s, bool immersive = true) {
    s.model = 138;
    s.For(100);
    if (immersive) s.Swing();
    else {
        s.hands.input.right.squeeze = .9f;
        s.Until(4, "the grip aims");
        s.For(300);
        s.hands.input.right.trigger = 1;
        s.For(100);
        s.hands.input.right.trigger = 0;
    }
    for (const auto end = s.clock + 2000; !s.native.created; s.Step()) Check(s.clock < end, s.Where("the throw leaves the hand"));
    s.extra = kAway;
    s.For(1300);  // the throw of the game has ended, and it says that it is ready with nothing in the hand
    s.feed.TakeTicks();
}

// The strongest tick of the right hand over the next moments. The session takes the ticks in each frame.
float Felt(Session& s, std::uint64_t ms) {
    float most = 0;
    for (const auto end = s.clock + static_cast<double>(ms); s.clock < end;) {
        s.Step();
        most = std::max(most, s.feed.TakeTicks().right.amplitude);
    }
    return most;
}

void TheHandWaits() {
    for (const int fps : {45, 72, 120}) {
        Session s(true, fps, 16);
        IntoTheAir(s);
        Check(s.native.created == 1 && Triggers(s.game) == Triggered{0, 0}, s.Where("the open hand asks for nothing"));
        s.hands.input.right.squeeze = .9f;
        s.hands.input.left.active = true;
        s.hands.input.left.trigger = s.hands.input.right.trigger = 1;
        for (const auto end = s.clock + 1500; s.clock < end; s.Step())
            Check(Triggers(s.game) == Triggered{0, 0}, s.Where("no closed hand and no aim button raise what is not there"));
        s.hands.input.left.trigger = s.hands.input.right.trigger = 0;
        s.Swing();
        s.For(500);
        Check(s.native.created == 1 && s.native.state == 2 && Sent(s.game, "arms").find(" swing ") == std::string::npos,
              s.Where("and a second stroke throws nothing"));
    }
}

void ItComesBack() {
    for (const int fps : {45, 72, 120}) {
        Session s(true, fps, 16);
        IntoTheAir(s);
        s.hands.input.right.squeeze = .9f;  // closed to catch it
        Check(!Felt(s, 300), s.Where("nothing is felt while it is away"));
        s.extra = kBack;
        Check(Felt(s, 100) == .5f, s.Where("its return is felt"));
        const float more = Felt(s, 100);
        s.extra.clear();
        Check(!more && !Felt(s, 200), s.Where("once"));
        Check(Triggers(s.game) == Triggered{255, 0}, s.Where("the hand that was closed holds it, without opening first"));
        s.hands.input.right.squeeze = 0;
        s.For(200);
        s.Swing();
        s.For(1500);
        Check(s.native.created == 2 && !s.native.cancelled, s.Where("and throws it again"));
    }
}

// The mod says no more than that it is in the hand once the game's word failed.
void AWordThatFailsFreesTheHand() {
    Session s(true, 72, 16);
    IntoTheAir(s);
    s.extra.clear();
    s.hands.input.right.squeeze = .9f;
    const float felt = Felt(s, 300);
    Check(Triggers(s.game) == Triggered{255, 0} && !felt, s.Where("the hand has its grip back, and no pulse"));
}

void WithTheGamesOwnThrow() {
    Session s(false, 72, 16);
    IntoTheAir(s, false);
    s.hands.input.right.trigger = 1;
    s.For(300);
    Check(Triggers(s.game) == Triggered{0, 0}, s.Where("grip and trigger rest while it is away"));
    s.hands.input.right.trigger = s.hands.input.right.squeeze = 0;
    s.extra = kBack;
    s.For(200);
    s.extra.clear();
    s.hands.input.right.squeeze = .9f;
    s.For(300);
    Check(Triggers(s.game) == Triggered{255, 0}, s.Where("and aim again after it is back"));
}

}  // namespace

int main() {
    TheHandWaits();
    ItComesBack();
    AWordThatFailsFreesTheHand();
    WithTheGamesOwnThrow();
}
