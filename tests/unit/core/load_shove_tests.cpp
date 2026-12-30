// The short shove from below that settles the load (issue 158): what counts as one, and all that must not.
#include "core/load_shove.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "load shove: %s\n", why);
    std::exit(1);
}

struct Player {
    unsigned ms;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::ListHand hand;
    core::LoadShove shove;
    bool open = true;
    int shoves = 0;

    explicit Player(unsigned frame) : ms(frame) {
        hand.tracked = hand.free = true;
        hand.at = core::Vec3{-.05f, 1.05f, .22f};  // low behind the middle of the back
    }
    // Goes on for so long while the hand, and the head when asked, rise by that much, evenly.
    void For(unsigned total, float rise = 0, float head_rise = 0) {
        const auto from = *hand.at, eyes = head.position;
        for (unsigned t = ms; t <= total; t += ms) {
            now += ms;
            const float part = static_cast<float>(t) / static_cast<float>(total / ms * ms);
            hand.at->y = from.y + rise * part;
            head.position.y = eyes.y + head_rise * part;
            shoves += shove.Follow(now, head, hand, open);
        }
    }
};

void Shoves(unsigned ms) {
    Player p(ms);
    p.For(500);
    Check(!p.shoves, "a rest is no shove");
    p.For(330, .13f);
    Check(p.shoves == 1, "13 cm in a third of a second is one");
    p.For(500);
    Check(p.shoves == 1, "and only one");
    p.For(500, -.13f);
    p.For(500);
    Check(p.shoves == 1, "the way down again is none");
    p.For(330, .13f);
    Check(p.shoves == 2, "but the next one from there is");
}

void NotOne(unsigned ms) {
    const auto quiet = [&](const char* why, auto change) {
        Player p(ms);
        change(p);
        Check(!p.shoves, why);
    };
    quiet("a hand that goes up slowly", [](Player& p) { p.For(500), p.For(1000, .20f); });
    quiet("a short nudge", [](Player& p) { p.For(500), p.For(300, .07f), p.For(500); });
    quiet("a hand that has not rested", [](Player& p) { p.For(150), p.For(330, .13f); });
    quiet("a closed hand", [](Player& p) { p.hand.grip = 1, p.For(500), p.For(330, .13f); });
    quiet("a finger on the trigger", [](Player& p) { p.hand.index = 1, p.For(500), p.For(330, .13f); });
    quiet("no list", [](Player& p) { p.open = false, p.For(500), p.For(330, .13f); });
    quiet("a drifting hand never seen by the cameras", [](Player& p) { p.hand.tracked = false, p.For(500), p.For(330, .13f); });
    quiet("finding the controller just before the rise", [](Player& p) {
        p.hand.tracked = false;
        p.For(500);
        p.hand.tracked = true;
        p.For(330, .13f);
    });
    quiet("a hand in front of him", [](Player& p) { p.hand.at->z = -.3f, p.For(500), p.For(330, .13f); });
    quiet("a hand at the shoulder blade", [](Player& p) { p.hand.at->y = 1.35f, p.For(500), p.For(330, .13f); });
    quiet("getting up, when the hand comes along with the head", [](Player& p) { p.For(500), p.For(330, .25f, .25f); });
    quiet("a crouch, when the hand stays and the head goes down", [](Player& p) { p.For(500), p.For(330, 0, -.20f); });
    quiet("a controller that the cameras find again farther up", [](Player& p) {
        p.For(500);
        p.hand.at->y += .12f;
        p.For(500);
    });
    quiet("one that they lose in the middle of it", [](Player& p) {
        p.For(500);
        p.For(99, .05f);
        p.hand.tracked = false;
        p.For(132, .08f);
    });
}

// 30 cm out to the right, where the list opens for a hand that reaches there. A shove there has no trial yet.
void FromTheSide(unsigned ms) {
    for (const bool side : {true, false}) {
        Player p(ms);
        p.hand.at->x = .30f;
        if (side) p.hand.fingers = core::Vec3{0, -1, 0};
        p.For(500);
        p.For(330, .13f);
        Check(p.shoves == 0, "only a shove under the middle of the pack arranges the load");
    }
}

}  // namespace

int main() {
    for (const unsigned ms : {11u, 33u}) {
        Shoves(ms);
        NotOne(ms);
        FromTheSide(ms);
    }
}
