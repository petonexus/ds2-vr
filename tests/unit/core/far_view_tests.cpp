// A hand closed before the eyes opens the circle. Nearby gestures must not open it.
#include "core/far_view.h"

#include <array>
#include <cstdio>
#include <cstdlib>

#include "core/mouth_breath.h"

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "far view: %s\n", why);
    std::exit(1);
}

struct Rig {
    FarView view;
    MouthBreath breath;
    Pose head{{0, .3826834f, 0, .9238795f}, {1, 1.7f, 2}};  // turned, so the place goes with it
    std::array<FistAtEye::Hand, 2> hands{};
    std::uint64_t now = 1000;
    bool may = true, pressed = false, walks = false, breathes = false;

    Rig() { Put(0, {-.2f, -.7f, 0}), Put(1, {.2f, -.7f, 0}), hands[0].free = hands[1].free = true; }
    void Put(std::size_t side, Vec3 at) { hands[side].grip = Pose{{}, head.position + Rotate(head.orientation, at)}; }
    bool Run(unsigned ms) {
        for (unsigned t = 0; t < ms; t += 11) {
            view.Follow(head, hands, may, pressed, walks, now += 11);
            const auto mouth = [&](std::size_t i) {
                return MouthBreath::Hand{hands[i].grip, view.holds(i) || view.mutes() ? 0 : hands[i].squeeze, hands[i].free};
            };
            breathes |= breath.Follow(head, {mouth(0), mouth(1)}, true, now);
        }
        return view.open();
    }
    // An open hand comes there and closes.
    bool Close(std::size_t side, Vec3 at) {
        Put(side, at);
        Run(300);
        hands[side].squeeze = 1;
        return Run(300);
    }
};

void Spyglass() {
    for (const std::size_t side : {0, 1}) {
        for (const Vec3 at : {Vec3{0, 0, -.15f}, {.05f, .02f, -.20f}, {-.05f, -.03f, -.12f}, {0, -.045f, -.13f}}) {
            Rig r;
            Check(r.Close(side, at) && r.view.holds(side) && !r.view.holds(1 - side), "a hand that closes before the eyes looks far");
            Check(!r.breathes, "and holds no breath");
            Check(!r.view.mutes(), "the other controls stay alive");
            r.walks = true;
            Check(r.Run(500), "he may walk a step with it");
            r.hands[side].grip.reset();
            Check(r.Run(1200), "the headset loses a hand this near for a while");
            Check(!r.Run(600), "but not for good");
        }
        Rig r;
        r.Close(side, {0, 0, -.15f});
        r.hands[side].squeeze = .1f;
        Check(!r.Run(11) && !r.view.holds(side), "it ends as the hand opens");
        r.Run(22);
        r.hands[side].squeeze = 1;
        Check(r.Run(300), "and the next close opens it again");
        r.Put(side, {.2f, -.5f, -.2f});
        Check(!r.Run(11), "it ends as the hand goes");
    }
    Rig quick;
    quick.Put(1, {0, 0, -.15f});
    quick.Run(100);
    quick.hands[1].squeeze = 1;
    Check(!quick.Run(100), "a hand that only passes by opens nothing yet");
}

void Quiet() {
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_far_view.inl"
    for (const Vec3 at : kNearby) {
        Rig r;
        Check(!r.Close(1, at) && !r.view.holds(1), "a hand that closed in his play opens nothing");
    }
#endif
    Rig mouth;
    mouth.Close(1, {0, -.12f, -.08f});
    Check(mouth.breathes, "the breath at the mouth is held as ever");
    Rig ear;
    Check(!ear.Close(1, {.14f, -.04f, .07f}), "a hand at the ear looks at nothing");

    Rig closed;
    closed.hands[1].squeeze = 1;
    closed.Run(100);
    closed.Put(1, {0, 0, -.15f});
    Check(!closed.Run(500), "a hand that arrives closed is a guard or a blow");
    Rig full;
    full.hands[1].free = false;
    Check(!full.Close(1, {0, 0, -.15f}), "nor does one that has something");

    Rig guard;
    guard.Put(0, {-.07f, 0, -.2f}), guard.Put(1, {.07f, 0, -.2f});
    guard.Run(200);
    guard.hands[0].squeeze = guard.hands[1].squeeze = 1;
    Check(!guard.Run(500), "two fists before the face are the guard");
    Rig late;
    late.Put(0, {-.07f, 0, -.2f});
    late.Close(1, {.07f, 0, -.2f});
    Check(!late.view.open(), "also when the second one is late");

    Rig away;
    away.may = false;
    Check(!away.Close(1, {0, 0, -.15f}), "in a menu it is nothing");
}

void Wheel() {
    Rig r;
    r.pressed = true;  // the hand that chose it is still closed on the wheel
    r.view.Choose();
    Check(r.Run(500) && r.view.mutes(), "it opens out of the wheel, and the closed hand does not end it");
    r.pressed = false;
    Check(r.Run(5000) && r.view.mutes(), "it stays while he looks");
    r.may = false;
    r.Run(100);
    r.may = true;
    Check(r.Run(100), "a frame without the world does not close it");
    r.pressed = true;
    Check(!r.Run(11), "any control closes it");
    Check(!r.Run(300) && r.view.mutes(), "and that press does nothing else");
    r.pressed = false;
    r.Run(11);
    Check(!r.view.mutes(), "the next one does");

    Rig walk;
    walk.view.Choose();
    walk.Run(100);
    walk.walks = true;
    Check(!walk.Run(11) && !walk.view.mutes(), "a step closes it, and he walks");

    Rig menu;
    menu.view.Choose();
    menu.Run(100);
    menu.may = false;
    menu.Run(400);
    menu.may = true;
    Check(!menu.Run(100), "what takes the world away ends it for good");
}

}  // namespace

int main() {
    Spyglass();
    Quiet();
    Wheel();
    std::puts("far_view: ok");
}
