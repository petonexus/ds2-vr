// Two pushes of both open hands before the eyes, with the numbers of his own (S014, 48:03), and what is none.
#include "core/eye_pushes.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "eye pushes: %s\n", why);
    std::exit(1);
}

struct Rig {
    EyePushes pushes;
    Pose head{{0, .3826834f, 0, .9238795f}, {1, 1.7f, 2}};  // turned, so the place goes with it
    std::array<EyePushes::Hand, 2> hands{};
    std::uint64_t now = 1000;
    unsigned step = 14;
    bool allowed = true;
    float out = .09f, up = -.03f, lag = 0, ahead = .13f;
    int heard = 0;

    Rig() { hands[0].open = hands[1].open = true; }
    void To(float to, unsigned ms) {
        const float from = ahead;
        const auto began = now;
        while (now < began + ms) {
            now += step;
            ahead = from + (to - from) * (std::min)(1.f, static_cast<float>(now - began) / static_cast<float>(ms));
            hands[0].grip = Pose{{}, head.position + Rotate(head.orientation, {-out, up, -ahead})};
            hands[1].grip = Pose{{}, head.position + Rotate(head.orientation, {out, up, -ahead + lag})};
            heard += pushes.Follow(head, hands, allowed, now);
        }
    }
    int Twice(unsigned way = 160, unsigned rest = 60, float far = .43f) {
        To(.13f, 100);
        for (int i = 0; i < 2; ++i) To(far, way), To(far, rest), To(.15f, way), To(.15f, rest);
        return heard;
    }
};

}  // namespace

int main() {
    for (const unsigned step : {8u, 11u, 14u, 33u}) {
        Rig p;
        p.step = step;
        Check(p.Twice() == 1, "two moves forward are heard once");
        p.To(.43f, 160);
        Check(p.heard == 1, "and a third is no second time");
    }
    Rig one;
    one.To(.13f, 200), one.To(.43f, 160), one.To(.43f, 3000), one.To(.15f, 160), one.To(.43f, 160);
    Check(!one.heard, "one move, and another one long after, are nothing");
    Rig slow;
    Check(!slow.Twice(1200), "nor hands that go out slowly");
    Rig little;
    Check(!little.Twice(160, 60, .22f), "nor a small one");
    Rig fists;
    fists.hands[0].open = false;
    Check(!fists.Twice(), "nor with a closed hand: that is a punch or the guard");
    Rig alone;
    alone.lag = .20f;
    Check(!alone.Twice(), "nor by one hand ahead of the other");
    Rig low;
    low.up = -.35f;
    Check(!low.Twice(), "nor before the chest");
    Rig wide;
    wide.out = .35f;
    Check(!wide.Twice(), "nor with the arms apart");
    Rig not_now;
    not_now.allowed = false;
    Check(!not_now.Twice(), "nor where it may not open");
    Rig lost;
    lost.To(.13f, 100), lost.To(.43f, 160);
    for (auto& hand : lost.hands) hand.grip.reset();
    for (int i = 0; i < 20; ++i) lost.now += 11, lost.pushes.Follow(lost.head, lost.hands, true, lost.now);
    lost.ahead = .13f;
    lost.To(.13f, 50), lost.To(.43f, 160);
    Check(!lost.heard, "and hands that the headset lost begin anew");
    std::puts("eye pushes: ok");
}
