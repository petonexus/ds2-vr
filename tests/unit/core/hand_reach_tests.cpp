// A hand that takes hold of what the game offers, the gun back at the hip, and both straps off the shoulders.
#include "core/hand_reach.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand reach: %s\n", why);
    std::exit(1);
}

constexpr core::HandCurl kOpen{0, 0, 0}, kFist{0, 1, 1};

struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    bool held = false;
    int presses = 0;
    std::uint64_t down = 0, longest = 0;

    Player() {
        for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0), hands[side].curl = kOpen, hands[side].free = true;
    }
    void Put(std::size_t side, float out, float up, float ahead) {
        hands[side].grip = core::Pose{{}, head.position + core::Vec3{side ? out : -out, up, -ahead}};
    }
    std::optional<core::FloorAxes> Axes() const { return core::FloorAxesOf(head); }
    template <class Follow>
    void For(unsigned total, Follow follow) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            const bool button = follow();
            presses += button && !held;
            down = button ? down + ms : 0;
            longest = std::max(longest, down);
            held = button;
        }
    }
};

void Use() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Player p;
        p.ms = ms;
        core::ReachUse use;
        auto offer = core::UseOffer::None;
        const auto follow = [&] { return use.Follow(p.now, p.head, p.Axes(), p.hands, offer, true); };
        const auto grab = [&](unsigned closed) {
            p.Put(side, .15f, -.3f, .5f);
            p.hands[side].curl = kOpen;
            p.For(300, follow);
            p.hands[side].curl = kFist;
            p.For(closed, follow);
        };
        grab(500);
        Check(!p.presses, "a hand that closes on nothing does nothing");
        offer = core::UseOffer::Tap;
        p.For(500, follow);
        Check(!p.presses, "nor does one that was closed before the offer");
        grab(1000);
        Check(p.presses == 1 && p.longest <= 160, "it takes what is offered, with one short press");
        p.hands[side].free = false;
        grab(500);
        p.hands[side].free = true;
        Check(p.presses == 1, "a hand that holds something takes nothing");
        p.hands[1 - side].curl = kFist;
        grab(500);
        p.hands[1 - side].curl = kOpen;
        Check(p.presses == 1, "nor do two fists");
        offer = core::UseOffer::Hold;
        p.longest = 0;
        grab(1500);
        Check(p.presses == 2 && p.held && p.longest >= 1300, "what the game wants held is held, from a moment after the hand has closed");
        p.hands[side].curl = kOpen;
        p.For(100, follow);
        Check(!p.held, "until the hand opens");
        grab(400);
        Check(p.presses == 3 && p.held, "again");
        // The mod shows no offer while the button is down, and a look at the game's records misses now and then.
        offer = core::UseOffer::None;
        p.For(2500, follow);
        Check(p.presses == 3 && p.held, "a hold goes on without a look at the offer, for as long as the hand is closed");
        p.hands[side].grip.reset();
        p.hands[side].free = false;
        p.For(500, follow);
        Check(p.presses == 3 && p.held, "also out of the cameras' sight");
        p.Put(side, .15f, -.3f, .5f);
        p.hands[side].free = true;
        p.For(6500, follow);
        Check(p.presses == 3 && !p.held, "but not for ever");
        offer = core::UseOffer::Tap;
        p.hands[side].curl = kOpen;
        p.Put(side, .15f, -.3f, .2f);
        p.For(300, follow);
        p.hands[side].curl = kFist;
        p.For(300, follow);
        Check(p.presses == 3, "a hand near the body is not stretched out");
        // The game rewrites its records, so a look at a standing offer misses now and then.
        p.Put(side, .15f, -.3f, .5f);
        p.hands[side].curl = kOpen;
        p.For(500, follow);
        offer = core::UseOffer::None;
        p.For(100, follow);
        offer = core::UseOffer::Tap;
        p.For(30, follow);
        p.hands[side].curl = kFist;
        p.For(300, follow);
        Check(p.presses == 4, "an offer that was missed for a moment still stands");
        p.hands[side].curl = kOpen;
        p.For(500, follow);
        offer = core::UseOffer::None;
        p.For(250, follow);
        p.hands[side].curl = kFist;
        p.For(300, follow);
        Check(p.presses == 4, "one that has ended does not");
    }
}

void TrackingDuringClosing() {
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Player p;
        core::ReachUse use;
        const auto follow = [&] { return use.Follow(p.now, p.head, p.Axes(), p.hands, core::UseOffer::Tap, true); };
        p.Put(side, .15f, -.3f, .5f);
        p.For(400, follow);
        p.hands[side].curl = kFist;
        p.For(55, follow);
        p.hands[side].grip.reset();
        p.For(50, follow);
        p.Put(side, .15f, -.3f, .5f);
        p.For(400, follow);
        Check(!p.presses, "losing the closing hand before the tap cancels the reach");
    }
}

// A touch of the grip is X once, and the grip kept closed is X kept down. The game takes no tap that is
// longer than 0.22 s, so where it wants one a hand that stays closed may not keep the button down.
void ShortAndLongGrip() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        const auto down = [&](core::UseOffer offer, unsigned closed) {
            Player p;
            p.ms = ms;
            core::ReachUse use;
            const auto follow = [&] { return use.Follow(p.now, p.head, p.Axes(), p.hands, offer, true); };
            p.Put(1, .15f, -.3f, .5f);
            p.For(400, follow);
            p.hands[1].curl = kFist;
            p.For(closed, follow);
            p.hands[1].curl = kOpen;
            p.For(600, follow);
            Check(p.presses == 1 && !p.held, "one grip is one press, and it ends");
            return p.longest;
        };
        for (const auto offer : {core::UseOffer::Tap, core::UseOffer::Hold}) {
            const auto touch = down(offer, 60);
            Check(touch >= 100 && touch <= 160, "a touch of the grip is one short press, also when the hand is open again before it");
        }
        Check(down(core::UseOffer::Tap, 2000) <= 160, "a grip kept closed where the game wants a tap is still a tap");
        const auto kept = down(core::UseOffer::Hold, 2000);
        Check(kept >= 1800 && kept <= 2000, "and where it wants a hold the button stays down until the hand opens");
    }
}

// A blow, a guard and a strap beside a door, a vehicle or a terminal press nothing, and his own calm closings do.
void OnlyACalmHand() {
    for (const unsigned ms : {8u, 11u, 36u}) for (const auto offer : {core::UseOffer::Tap, core::UseOffer::Hold}) {
        const auto played = [&](float speed, float finger, unsigned finger_after, float other, unsigned other_after, float ahead) {
            Player p;
            p.ms = ms;
            core::ReachUse use;
            const auto follow = [&] { return use.Follow(p.now, p.head, p.Axes(), p.hands, offer, true); };
            p.Put(1, .15f, -.2f, ahead);
            p.For(400, follow);
            p.hands[1].curl.grip = 1;
            for (unsigned t = 0; t < 500; t += ms) {
                ahead += speed * static_cast<float>(ms) / 1000;
                p.Put(1, .15f, -.2f, std::min(ahead, .75f));
                if (t >= finger_after) p.hands[1].curl.index = finger;
                if (t >= other_after) p.hands[0].curl.grip = other;
                p.For(ms, follow);
            }
            return p.presses;
        };
        Check(played(.8f, 0, 0, 0, 0, .5f) == 1, "his fastest closing uses what is offered");
        Check(!played(.1f, 1, 0, 0, 0, .5f), "grip and trigger together are a blow, however slow");
        Check(!played(.1f, 1, 72, 0, 0, .5f), "also when the trigger comes a moment after the grip");
        Check(!played(2.5f, 0, 0, 0, 0, .36f), "and so is a fast fist");
        Check(!played(.1f, 0, 0, 1, 72, .5f), "the other fist closing after it is a guard");
        Check(!played(.1f, 0, 0, 0, 0, .25f), "and a hand at its strap is not stretched out");
    }
}

// The word on a piece of cargo beside a hand comes up to 100 ms late. A hand that has closed on a piece boards no truck.
void WaitsForThePiece() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const unsigned late : {0u, 40u, 100u, 200u}) {
        Player p;
        p.ms = ms;
        core::ReachUse use;
        bool allowed = true;
        const auto follow = [&] { return use.Follow(p.now, p.head, p.Axes(), p.hands, core::UseOffer::Tap, allowed); };
        p.Put(1, .15f, -.3f, .5f);
        p.For(400, follow);
        p.hands[1].curl = kFist;
        p.For(late, follow);
        allowed = false;
        p.For(400, follow);
        Check(p.presses == (late == 200), late == 200 ? "it uses what is offered soon after it has closed" : "a hand that has closed on a piece uses nothing");
    }
}

// The gun in an open hand, as he carries it, and one squeeze at the hip.
void Holster() {
    for (const unsigned ms : {8u, 11u, 33u, 42u}) {
        const auto presses = [&](float out, float up, float ahead, unsigned closed, bool gun, float trigger, float rises) {
            Player p;
            p.ms = ms;
            core::HipReturn back;
            const auto follow = [&] { return back.Follow(p.now, p.head, p.Axes(), p.hands[1], gun, true); };
            p.Put(1, .15f, -.3f, .5f);
            p.For(500, follow);
            p.Put(1, out, up, ahead);
            p.For(500, follow);
            Check(!p.presses && !back.Squeezes(p.now), "an arm that hangs at the hip with an open hand keeps the gun");
            p.hands[1].curl = {trigger, 1, 1};
            for (unsigned t = 0; t < closed; t += ms) {
                p.Put(1, out, up + rises * static_cast<float>(t) / 1000, ahead);
                p.For(ms, follow);
            }
            const bool aims = !back.Squeezes(p.now);
            p.hands[1].curl = kOpen;
            p.For(500, follow);
            Check(p.longest <= 190, "a short press");
            Check(!p.presses || !aims, "and the squeeze that puts it away aims nothing");
            return p.presses;
        };
        struct HipSqueeze { float out, up, ahead; unsigned ms; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_hip_squeeze.inl"
#else
        constexpr HipSqueeze kLong{.25f, -.72f, .05f, 1000};
#endif
        Check(presses(kLong.out, kLong.up, kLong.ahead, kLong.ms, true, 0, 0) == 1, "one squeeze at the hip puts the gun away");
        Check(presses(.28f, -.70f, 0, 200, true, 0, 0) == 1, "so does a short one");
        Check(!presses(.18f, -.59f, .07f, 770, false, 0, 0), "without a gun there is nothing to put away");
        Check(!presses(.18f, -.59f, .07f, 770, true, 1, 0), "a finger on the trigger keeps it");
        Check(!presses(.28f, -.70f, .4f, 770, true, 0, 0), "and in front of the body it stays");
        Check(!presses(.28f, -.65f, 0, 500, true, 0, 1.f), "a hand that closes on its way up means to aim");
        Player drawn;
        drawn.ms = ms;
        core::HipReturn back;
        bool gun = false;
        const auto follow = [&] { return back.Follow(drawn.now, drawn.head, drawn.Axes(), drawn.hands[1], gun, true); };
        drawn.hands[1].curl = kFist;
        drawn.Put(1, .28f, -.70f, 0);
        drawn.For(300, follow);
        gun = true;
        drawn.For(500, follow);
        drawn.hands[1].curl = kOpen;
        drawn.For(500, follow);
        Check(!drawn.presses, "the squeeze that has just drawn a gun at the hip does not put it back");
    }
}

// Where both hands closed on the straps and where they went, in metres: out, up and ahead of the eyes, right hand.
struct Pull { float out, up, ahead, to_out, to_up, to_ahead; unsigned ms; };

int Pulls(const Pull& pull, unsigned ms, bool both = true, bool backpack = true, float trigger = 0, std::uint64_t* longest = nullptr,
          unsigned off_after = 1200) {
    Player p;
    p.ms = ms;
    core::PackPull pack;
    std::optional<std::uint64_t> pressed;
    const auto follow = [&] {
        const bool on = backpack && !(pressed && p.now - *pressed >= off_after);
        const bool button = pack.Follow(p.now, p.head, p.Axes(), p.hands, on, true);
        if (button && !pressed) pressed = p.now;
        return button;
    };
    p.For(300, follow);
    for (std::size_t side = 0; side < 2; ++side) p.Put(side, pull.out, pull.up, pull.ahead);
    p.For(100, follow);
    for (std::size_t side = both ? 0u : 1u; side < 2; ++side) p.hands[side].curl = {trigger, 1, 1};
    p.For(600, follow);
    Check(!p.presses, "hands that hold the straps only hold them");
    for (unsigned t = ms; t < pull.ms + ms; t += ms) {
        const float part = std::min(1.f, static_cast<float>(t) / static_cast<float>(pull.ms));
        for (std::size_t side = 0; side < 2; ++side)
            p.Put(side, pull.out + (pull.to_out - pull.out) * part, pull.up + (pull.to_up - pull.up) * part, pull.ahead + (pull.to_ahead - pull.ahead) * part);
        p.For(ms, follow);
    }
    p.For(4000, follow);
    if (longest) *longest = p.longest;
    return p.presses;
}

void Pack() {
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_pack.inl"
    const auto& pulls = kHis;
#else
    // Synthetic pulls to either side and down, and a small adjustment for balance.
    constexpr Pull pulls[]{{.14f, -.22f, .02f, .50f, -.22f, .02f, 250}, {.18f, -.22f, .05f, .18f, -.66f, .05f, 300}};
    constexpr Pull kBalance[]{{.14f, -.22f, .02f, .22f, -.29f, .02f, 250}};
#endif
    for (const unsigned ms : {8u, 11u, 33u, 42u}) {
        for (const auto& pull : pulls) {
            Check(Pulls(pull, ms) == 1, "both straps held, both arms opened or pulled down, and the backpack comes off");
            Check(!Pulls(pull, ms, false), "one hand is not enough");
            Check(!Pulls(pull, ms, true, false), "without a backpack there is nothing to take off");
            Check(!Pulls(pull, ms, true, true, 1), "and fists hold no strap");
        }
        for (const auto& pull : kBalance) Check(!Pulls(pull, ms), "straps pulled for the balance keep it on");
        Check(!Pulls({.12f, -.30f, .40f, .60f, -.30f, .30f, 500}, ms), "nor do hands that closed in front of the body");
        std::uint64_t longest = 0;
        Check(Pulls(pulls[0], ms, true, true, 0, &longest) == 1 && longest >= 1200 && longest <= 1450, "the button is held until the backpack is off");
        Pulls(pulls[0], ms, true, true, 0, &longest, 60000);
        Check(longest <= 2700, "and not for ever if the game keeps it on");
    }
}

}  // namespace

int main() {
    OnlyACalmHand();
    Use();
    TrackingDuringClosing();
    ShortAndLongGrip();
    WaitsForThePiece();
    Holster();
    Pack();
    std::puts("hand reach: ok");
}
