// The same hands take straps, remove the pack, fight, collect crystals and reach behind for cargo.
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

void BentElbows() {
    Rig p;
    p.c.input.left.stick_y = 1;
    const auto put = [&](float left, float right) {
        p.Put(0, left, -.28f, .18f);
        p.Put(1, right, -.24f, .21f);
    };
    const core::ArmReach reach{{70, 55}};
    put(.43f, .37f);
    p.Run(300);
    Check(!p.feed.arms_open(), "untouched profiles keep 45 cm on each side");
    p.feed.SetArmReach(reach);
    put(.41f, .58f);
    p.Run(240);
    Check(!p.feed.arms_open(), "one long reach cannot make up for the other");
    put(.53f, .35f);
    p.Run(240);
    Check(!p.feed.arms_open(), "the shorter arm must also clear the margin of ordinary play");
    put(.43f, .37f);
    for (int i = 0; i != 20; ++i) {
        p.feed.SetArmReach(reach);  // as the VR session does on every frame
        p.Frame1();
        if (i < 11) Check(!p.feed.arms_open(), "settle as before");
    }
    Check(p.feed.arms_open() && p.triggers == std::pair{255, 255}, "a comfortable spread holds both straps");
    put(.36f, .32f);
    p.Run(350);
    Check(p.feed.arms_open(), "both elbows can bend further after activation");
    put(.34f, .37f);
    p.Frame1();
    Check(!p.feed.arms_open() && p.triggers == std::pair{0, 0}, "one arm coming in lets go");
    put(.46f, .41f);
    p.Run(200);
    Check(p.feed.arms_open(), "can brace again");
    p.Put(1, .39f, -.44f, -.17f);
    p.Run(300);
    Check(!p.feed.arms_open() && p.triggers == std::pair{0, 0}, "the shorter arm can still reach behind for the cargo list");
    put(.44f, .38f);
    p.Run(200);
    p.feed.SetArmReach({});
    p.Run(250);
    Check(!p.feed.arms_open(), "reset does not inherit the previous hold margin");
}

void CargoOffered() {
    for (const bool spread : {false, true}) {
        Rig p;
        p.c.input.left.stick_y = 1;
        for (std::size_t i = 0; i < 2; ++i) p.Put(i, spread ? .56f : .16f, -.26f, .03f);
        p.Run(250);
        if (spread) Check(p.feed.arms_open(), "already steady before a cargo offer");
        else p.Close(0, 1), p.Close(1, 1);
        p.feed.TakeTicks();
        p.more += R"(, "offered": [false, true])";
        p.Frame1();
        const auto ticks = p.feed.TakeTicks();
        Check(!ticks.left.Any() && !ticks.right.Any(), "no strap confirmation as cargo is offered");
        Check(p.triggers == std::pair{0, 0}, "the prompt precedes proximity and takes priority on its first frame");
        p.Run(300);
        Check(!p.feed.arms_open() && p.triggers == std::pair{0, 0} && !p.all, "the hands stay free while the prompt is up");
    }
}

void WaitForBoth() {
    Rig p;
    p.c.input.left.stick_y = 1;
    for (std::size_t i = 0; i < 2; ++i) {
        p.Put(i, .16f, -.39f, .03f);
        p.Close(i, .65f);
    }
    p.Frame1();
    const auto caught = p.feed.TakeTicks();
    Check(caught.left.Any() && caught.right.Any(), "two catches at once");
    // The game can mark the second hand busy trying to guard while it gives the first its strap.
    p.uses = R"("strap", "busy")";
    p.more += R"(, "guard": [false, true])";
    p.Close(0, .5f);
    p.Close(1, .5f);
    for (int i = 0; i < 42; ++i) {
        p.Frame1();
        Check(p.triggers == std::pair{255, 255}, "a slight relaxation holds through the guard reply");
        const auto kept = p.feed.TakeTicks();
        Check(!kept.left.Any() && !kept.right.Any(), "the guard reply does not repeat the confirmation");
    }
    p.uses = R"("strap", "strap")";
    for (unsigned ms = 0; ms < 300; ms += 11) {
        p.Frame1();
        const auto kept = p.feed.TakeTicks();
        Check(!kept.left.Any() && !kept.right.Any(), "the game catching up does not repeat the confirmation");
    }
    p.Close(1, 0);
    p.Frame1();
    Check(p.triggers == std::pair{0, 0}, "one open hand ends preventive bilateral support");
}

void JumpThrough() {
    Rig p;
    p.c.input.left.stick_y = 1;
    // A wide throw from the belt to over the eyes in 308 ms spends more than 120 ms in the spread zone.
    for (int n = 0; n <= 28; ++n) {
        for (std::size_t i = 0; i < 2; ++i) p.Put(i, .5f, -.70f + .035f * static_cast<float>(n), .05f);
        p.feed.SetRun(core::RunWord{true, false, false});
        p.Frame1();
        Check(!p.feed.arms_open() && p.triggers == std::pair{0, 0}, "no strap pulse on the way up");
    }
    Check((p.all & core::kPadA) && !(p.all & (core::kPadB | core::kPadY)), "the wide throw still jumps");
}

void ListAndCollect() {
    for (unsigned side : {0u, 1u}) {
        Rig p;
        p.c.input.left.stick_y = .55f;
        p.feed.SetCollects(true);
        p.Put(side, .43f, -.60f, -.18f);
        for (int i = 0; i < 90; ++i) p.Frame1(true);
        if (!side) {
            Check(p.all & core::kPadY, "the left hand can still collect while the right hand browses cargo");
            continue;
        }
        Check(!(p.all & core::kPadY), "a low right hand browsing cargo takes no crystal");
        p.Put(1, .43f, -.60f, .1f);
        p.Run(250);
        Check(!(p.all & core::kPadY), "the list adds no time to the next hold");
        p.Run(100);
        Check(p.all & core::kPadY, "the normal hold suffices as soon as the list closes");
    }
}

void StationaryReach() {
    for (std::size_t side = 0; side < 2; ++side) for (const int end_cm : {32, 46}) for (const bool crouched : {false, true}) {
        Rig p;
        p.game.crouched = crouched;
        p.feed.SetCollects(true);
        p.feed.TakeTicks();
        // The feed clears walking feedback when reading the next pair of hands.
        std::array<unsigned, 2> pulses{};
        const auto sample = [&] {
            p.Frame1();
            const auto tick = p.feed.TakeTicks();
            if (tick.left.Any()) ++pulses[0];
            if (tick.right.Any()) ++pulses[1];
        };
        const auto reach = [&](bool both) {
            for (int i = 20; i <= end_cm; ++i) {
                const auto out = .01f * static_cast<float>(i);
                p.Put(side, out, -.62f, .10f);
                if (both) p.Put(1 - side, out, -.62f, .10f);
                sample();
            }
            for (int i = 0; i < 38; ++i) sample();
        };
        reach(true);
        Check(!p.all && !pulses[0] && !pulses[1], "spreading both arms low while stopped takes nothing");
        p.Lower();
        for (int i = 0; i < 19; ++i) sample();
        reach(false);
        Check(p.all == core::kPadY && p.pulled == std::array{0, 0}, "one reach from rest collects without taking either strap");
        Check(pulses[side] == 1 && !pulses[1 - side], "only the reaching hand feels the crystal, once");
        for (int i = 0; i < 14; ++i) sample();
        p.Clear();
        for (int i = 0; i < 82; ++i) sample();
        Check(!p.all && pulses[side] == 1 && !pulses[1 - side], "a held pose does not take a second crystal");
    }
}

}  // namespace

int main() {
    BentElbows();
    WidePull();
    GiveWay();
    CargoOffered();
    WaitForBoth();
    JumpThrough();
    ListAndCollect();
    StationaryReach();
    std::puts("body balance: ok");
}
