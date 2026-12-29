// Both sticks held are the game's Start. The times are those of his headset run S017: at 46:20.1 the left stick went
// down with the left one 0.26 off its rest, the right one 36 ms later, up at 0.144 and 0.181 s. His single clicks were 40 to 210 ms.
#include "core/stick_chord.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "stick chord: %s\n", what);
    std::exit(1);
}

constexpr std::uint16_t L = core::kPadLeftStick, R = core::kPadRightStick, S = core::kPadStart;
std::int16_t Axis(float travel) { return static_cast<std::int16_t>(travel * 32767); }

struct Rig {
    core::StickChord chord;
    std::uint64_t now = 1000;
    bool world = true, no_menu = false;
    core::HoldOffer offer = core::HoldOffer::None;
    std::optional<float> share;
    std::uint16_t bound = L | R;
    std::uint16_t all = 0;
    core::PadSample pad;
    std::uint16_t Step(std::uint16_t down, float lx = 0, float ly = 0, float rx = 0, unsigned ms = 36) {
        now += ms;
        pad = {now, {{Axis(lx), Axis(ly)}, {Axis(rx), 0}}, {down}};
        chord.Follow(world, bound, pad, no_menu, offer, share);
        all |= pad.keys.buttons;
        return pad.keys.buttons;
    }
    void For(unsigned ms, std::uint16_t down, float lx = 0, float ly = 0, float rx = 0) {
        for (unsigned t = 0; t < ms; t += 36) Step(down, lx, ly, rx);
    }
};

void HoldIsStart() {
    for (const auto first : {L, R}) {
        Rig rig;
        rig.Step(0);
        Check(!rig.Step(first, .18f, .19f), "the first click waits");
        Check(!rig.Step(L | R, .18f, .19f, .9f) && rig.pad.sticks.left == core::PadStick{} && rig.pad.sticks.right == core::PadStick{},
              "the second begins the pair, and no stick moves him");
        for (int i = 0; i < 80; ++i) {
            rig.Step(L | R, .5f, .5f, .9f);
            Check(rig.pad.sticks.left == core::PadStick{} && rig.pad.sticks.right == core::PadStick{}, "however they lean while held");
        }
        Check(rig.pad.keys.buttons == S && rig.all == S, "held, it is Start and nothing else");
        rig.all = 0;
        rig.For(500, first, .5f, .5f, .9f);
        Check(!rig.all && rig.pad.sticks.left == core::PadStick{} && rig.pad.sticks.right == core::PadStick{},
              "a stick that is still down says nothing, nor does one that still leans");
        rig.For(100, 0);
        rig.Step(0, 1);
        Check(!rig.all && rig.pad.sticks.left.x == Axis(1), "after a rest they are the player's again");
        rig.For(150, L, 0, 1);
        Check(rig.all == L, "and so are the clicks");
    }
    Rig quick;  // what he did at 46:20.1
    quick.Step(0);
    quick.Step(L, .18f, .19f);
    quick.For(108, L | R, .18f, .19f);
    quick.Step(L);
    quick.For(500, 0);
    Check(!quick.all, "both clicked for a moment open no menu, jump nowhere and start no run");
}

void SingleClicks() {
    Rig run;
    run.For(200, 0, 0, .9f);
    Check(run.Step(L, 0, .9f) == L && run.Step(0, 0, .9f) == 0, "a click while he walks passes in the same frame");
    Check(run.Step(R, 0, .9f) == R, "and so does a jump");
    Check(run.Step(L | R, 0, .9f) == (L | R) && !(run.all & S), "both of them in a run are no pair");
    for (const auto button : {L, R}) {
        for (const unsigned ms : {36u, 72u, 108u, 216u, 700u}) {
            Rig rig;
            rig.For(100, 0);
            unsigned frames = 0, waited = 0;
            for (unsigned t = 0; t < ms + 400; t += 36) {
                const auto out = rig.Step(t < ms ? button : std::uint16_t{0});
                Check(!(out & ~button), "a single click is that click alone");
                if (out) ++frames;
                else if (!frames) ++waited;
            }
            Check(frames >= 2 && waited <= 3, "short or long, it comes in full within a tenth of a second");
        }
    }
    Rig apart;  // 46:10.8: the left one, and 0.3 s after its end the right one
    apart.Step(0);
    apart.For(200, L);
    apart.For(300, 0);
    apart.For(200, R);
    Check(apart.all == (L | R), "two clicks one after the other are two clicks");
    Rig late;
    late.Step(0);
    late.For(600, R);
    late.For(600, L | R);
    Check(!(late.all & S), "nor is a pair what comes to a stick that was held before");
}

void Elsewhere() {
    Rig rig;
    rig.world = false;
    rig.Step(0);
    Check(rig.Step(L) == L && rig.Step(L | R) == (L | R), "a menu has its own clicks at once");
    rig.world = true;
    rig.all = 0;
    rig.For(600, L | R);
    Check(!(rig.all & S), "and one held out of a menu is no pair in the world");
    Rig opens;
    opens.Step(0);
    opens.For(400, L | R);
    Check(opens.all == S, "Start opens a menu");
    opens.world = false;
    opens.all = 0;
    opens.For(400, L | R);
    opens.For(400, L);
    Check(!opens.all, "which gets nothing of what is still held");
    opens.Step(0);
    Check(opens.Step(L) == L, "and everything after it");
}

// Run S029, 45:25.6: he held both beside the truck for 1.45 s. Start took first person away 0.15 s after it went down.
void HoldOutlivesTheCamera() {
    for (const unsigned held : {1450u, 4000u}) {
        Rig rig;
        rig.no_menu = true;
        rig.Step(0);
        rig.For(400, L | R, .1f, .1f);
        Check(rig.pad.keys.buttons == S, "Start is down");
        rig.world = false;
        for (unsigned t = 400; t < held; t += 36) {
            rig.Step(L | R, .1f, .1f);
            Check(rig.pad.keys.buttons == S && rig.pad.sticks.left == core::PadStick{}, "and stays down without first person");
        }
        rig.all = 0;
        rig.For(100, R);
        rig.For(100, 0);
        Check(!rig.all, "until one of them is let go, and that one says nothing");
        rig.world = true;
        rig.For(100, 0);
        rig.For(150, L);
        Check(rig.all == L, "then the clicks are his again");
    }
    Rig menu;
    menu.no_menu = true;
    menu.Step(0);
    menu.For(400, L | R);
    menu.world = false;
    menu.For(200, L | R);
    menu.no_menu = false;
    menu.all = 0;
    menu.For(500, L | R);
    menu.no_menu = true;
    menu.For(500, L | R);
    Check(!menu.all, "a menu that opens ends it for good");
    Rig early;
    early.no_menu = true;
    early.Step(0);
    early.For(144, L | R);
    early.world = false;
    early.For(1000, L | R);
    Check(!early.all, "and first person that goes before Start is down is no hold");
}

// Run S030, 38:49.94: both down beside the truck, up at 38:50.93, after the picture had gone flat at 38:50.30. The truck
// had three boxes on it, and the game refused: the line dimmed, with a warning on its button.
void ComesApartInHisEyes() {
    using enum core::HoldOffer;
    constexpr std::uint16_t K = core::kPadKeepsView;
    for (const unsigned held : {990u, 3600u}) {
        Rig rig;
        rig.no_menu = true;
        rig.offer = Open;
        rig.Step(0);
        rig.Step(R);
        rig.For(held, L | R, .1f, .1f);
        Check(rig.pad.keys.buttons == (S | K) && rig.all == (S | K), "the button is down and says that the camera stays");
        Check(rig.chord.purpose() == Open, "for as long as he holds");
        rig.offer = None;
        Check(rig.Step(L | R) == (S | K), "also when the vehicle is gone");
        rig.Step(0);
        Check(!rig.pad.keys.buttons && rig.chord.purpose() == None, "and not after it");
    }
    Rig loaded;
    loaded.no_menu = true;
    loaded.offer = Refused;
    loaded.Step(0);
    loaded.Step(R);
    loaded.For(144, L | R);
    Check(loaded.chord.purpose() == None, "both clicked by accident ask for nothing");
    loaded.For(850, L | R);
    Check(!loaded.all && loaded.chord.purpose() == Refused, "with cargo on it the game would only open its menu, so it gets nothing");
    loaded.offer = Open;
    loaded.For(200, L | R);
    Check(!loaded.all, "nor in the middle of a hold");
    Rig elsewhere;
    elsewhere.Step(0);
    elsewhere.For(990, L | R);
    Check(elsewhere.all == S, "with no vehicle the camera is given back for the menu");
}

// The same hold, let go after the 0.79 s that the game had counted: its terminal belongs on the flat page.
void LetGoTooSoon() {
    constexpr std::uint16_t K = core::kPadKeepsView;
    const auto hold = [](float counted) {
        Rig rig;
        rig.no_menu = true;
        rig.offer = core::HoldOffer::Open;
        rig.share = 0.f;
        rig.Step(0);
        rig.Step(R);
        rig.For(990, L | R);
        rig.share = counted;
        rig.Step(L | R);
        Check(rig.pad.keys.buttons == (S | K), "down with the camera kept");
        return rig;
    };
    for (const std::uint16_t still : {std::uint16_t{0}, L}) {
        auto rig = hold(.79f / 3);
        Check(rig.Step(still, .6f) == S && rig.pad.sticks.left == core::PadStick{}, "the button stays while the camera goes back, and nothing moves him");
        rig.world = false;
        Check(rig.Step(still) == S, "also once it is back");
        rig.For(300, still);
        Check(!rig.pad.keys.buttons, "and comes up then, a tap for the game");
    }
    auto menu = hold(.1f);
    menu.Step(0);
    menu.world = menu.no_menu = false;
    Check(!menu.Step(0), "a menu that is there ends it at once");
    auto late = hold(.9f);
    Check(late.Step(0) == S, "near the end it asks for the camera too");
    late.Step(0);
    Check(!late.Step(0), "but only for a moment, or the vehicle would go after he let go");
    auto gone = hold(.99f);
    gone.share.reset();
    Check(!gone.Step(0), "nor after the vehicle has gone");
}

void HandsFeelTheCount() {
    using enum core::HoldOffer;
    const auto feel = [](float until, bool goes) {
        core::HoldPulse pulse;
        std::vector<core::Tick> felt;
        const auto take = [&](core::Tick tick) { if (tick.ms) felt.push_back(tick); };
        for (float t = 0; t < until; t += .011f) take(pulse.Follow(true, Open, t / 3));
        if (goes) for (int i = 0; i < 40; ++i) take(pulse.Follow(true, None, {}));
        return felt;
    };
    const auto his = feel(.79f, false);  // the game counted 0.8 of its 3 seconds in the hold above
    Check(his.size() == 2 && his[1].amplitude > his[0].amplitude, "a pulse at once and one after half a second");
    const auto whole = feel(3.02f, false);
    Check(whole.size() == 7 && whole.back().ms > 100, "six, and a long one at the end");
    for (std::size_t i = 1; i < whole.size(); ++i) Check(whole[i].amplitude > whole[i - 1].amplitude, "each stronger than the last");
    core::HoldPulse gone;
    for (float t = 0; t < 2.95f; t += .011f) gone.Follow(true, Open, t / 3);
    Check(gone.Follow(true, Open, {}).ms > 100 && !gone.Follow(true, Open, {}).ms, "the long one too when the vehicle goes with its line");
    core::HoldPulse walked;
    walked.Follow(true, Open, .4f);
    Check(!walked.Follow(true, Open, {}).ms, "but not when he only steps away from it");
    core::HoldPulse refused;
    const auto no = refused.Follow(true, Refused, 0.f);
    Check(no.again_ms && !refused.Follow(true, Refused, 0.f).ms, "two hard ones, once, for a loaded one");
    refused.Follow(false, None, {});
    Check(refused.Follow(true, Refused, 0.f).again_ms, "and again at the next try");
}

void LostControllers() {
    Rig rig;
    rig.Step(0);
    rig.bound = R;
    Check(rig.Step(R) == R, "without the other controller nothing waits");
    rig.Step(0);
    rig.For(200, 0);
    rig.all = 0;
    rig.bound = L | R;
    rig.For(300, L);
    rig.For(300, 0);
    Check(!rig.all, "and a click that comes back held is none");
}

}  // namespace

int main() {
    LostControllers();
    HoldIsStart();
    SingleClicks();
    Elsewhere();
    HoldOutlivesTheCamera();
    ComesApartInHisEyes();
    LetGoTooSoon();
    HandsFeelTheCount();
}
