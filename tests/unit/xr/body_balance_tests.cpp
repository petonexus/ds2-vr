// The same hands take straps, remove the pack, fight and reach behind for cargo.
#include "body_moves_fixture.h"

namespace {

void WidePull() {
    Rig p;
    p.c.input.left.stick_y = 1;
    for (std::size_t i = 0; i < 2; ++i) {
        p.Put(i, .15f, -.26f, .03f);
        p.Close(i, 1);
    }
    p.Run(350);
    Check(p.triggers == std::pair{255, 255} && !(p.all & core::kPadY), "holding both straps keeps the pack on");
    for (int n = 1; n <= 22; ++n) {
        for (std::size_t i = 0; i < 2; ++i) p.Put(i, .15f + .017f * static_cast<float>(n), -.32f, .03f);
        p.Frame1();
    }
    p.Run(350);
    Check(!p.feed.arms_open() && (p.all & core::kPadY) && p.triggers == std::pair{0, 0}, "a wide pull still takes the pack off");
}

void GiveWay() {
    Rig p;
    p.c.input.left.stick_y = 1;
    for (std::size_t i = 0; i < 2; ++i) p.Put(i, .53f, -.3f, .03f);
    p.Close(0, 1, 1);
    p.Close(1, 1, 1);
    p.Run(500);
    Check(!p.feed.arms_open(), "outstretched fists are not open hands");
    p.Close(0, 0);
    p.Close(1, 0);
    p.Run(200);
    Check(p.feed.arms_open(), "the open hands brace");
    p.Put(1, .39f, -.44f, -.22f);
    p.Run(350);
    Check(!p.feed.arms_open() && p.triggers == std::pair{0, 0}, "a reach behind for the cargo list ends the brace");
    p.Put(1, .53f, -.3f, .03f);
    p.Run(200);
    Check(p.feed.arms_open(), "back out again");
    p.game.armed = true;
    p.Frame1();
    Check(p.triggers == std::pair{0, 0}, "a fresh weapon reply must never receive the brace");
}

}  // namespace

int main() {
    WidePull();
    GiveWay();
    std::puts("body balance: ok");
}
