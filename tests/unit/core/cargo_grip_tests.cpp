#include "core/cargo_hold.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cargo hold: %s\n", why);
    std::exit(1);
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < .001f; }

}  // namespace

int main() {
    using By = core::CargoGrip::By;
    // A large case, 60 x 90 x 40 cm, turned about the vertical, with its origin at the bottom and a handle on top.
    const float s = .6f, c = .8f;
    const core::CargoBox box{{1, 2, .5f}, {c, s, 0}, {-s, c, 0}, {0, 0, 1}, {-.3f, -.45f, 0}, {.3f, .45f, .4f}};
    const auto at = [&](float x, float y, float z) { return box.at + box.right * x + box.forward * y + box.up * z; };
    const auto handle = at(0, .02f, .43f);

    // The handle wins, even with an edge nearer.
    const auto by_handle = core::ChooseCargoGrip(at(.05f, .08f, .46f), {}, box, handle);
    Check(by_handle && by_handle->by == By::Handle && Near(by_handle->at, handle), "a hand near the handle takes the handle");
    const core::CargoBox slim{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.05f, -.3f, -.2f}, {.05f, .3f, .2f}};
    const auto both = core::ChooseCargoGrip({.06f, .02f, .21f}, {}, slim, core::Vec3{0, .1f, .24f});
    Check(both && both->by == By::Handle, "the handle wins over an edge that is nearer");
    const auto by_glove = core::ChooseCargoGrip(at(0, .02f, .57f), at(0, .02f, .50f), box, handle);
    Check(by_glove && by_glove->by == By::Handle, "the drawn glove finds the handle too");
    Check(!core::ChooseCargoGrip(at(0, .02f, .60f), {}, box, handle), "a handle farther than the reach is not taken");
    // The case of 23:56 on 23 December, 56 x 14 x 39 cm and upright, with a handle of 23 cm on its narrow top. He closed the hand from
    // above, the palm just before the near edge and the fingers over the handle, and got it by the edge.
    const core::CargoBox upright{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.28f, -.07f, 0}, {.28f, .07f, .39f}};
    const core::Vec3 grip{0, 0, .43f};
    for (const float along : {0.f, .06f, -.12f}) {
        const auto top = core::ChooseCargoGrip({along, -.11f, .48f}, {}, upright, grip);
        Check(top && top->by == By::Handle && Near(top->at, grip), "over the top of a case the hand takes the handle");
    }
    const auto end = core::ChooseCargoGrip({.27f, 0, .43f}, {}, upright, grip);
    Check(end && end->by == By::Edge, "and at its end the edge");

    // Edges: from outside, over the corner, and from just inside the box.
    const auto edge = core::ChooseCargoGrip(at(.33f, .1f, .37f), {}, box, handle);
    Check(edge && edge->by == By::Edge && Near(edge->at, at(.3f, .1f, .4f)), "a hand near an edge takes the nearest point of it");
    const auto over = core::ChooseCargoGrip(at(.34f, -.2f, .44f), {}, box, {});
    Check(over && over->by == By::Edge && over->gap < .001f && Near(over->at, at(.3f, -.2f, .4f)), "over the edge there is no way to go along the face");
    // The knuckles are past the edge and a little nearer to it, four centimetres along it. The piece would jump by those into the palm.
    const auto along = core::ChooseCargoGrip(at(.296f, .1f, .42f), at(.32f, .14f, .41f), box, {});
    Check(along && Near(along->at, at(.3f, .1f, .4f)), "the edge that the palm is at, not the one under the knuckles");
    const auto within = core::ChooseCargoGrip(at(.28f, .1f, .37f), {}, box, {});
    Check(within && within->by == By::Edge && Near(within->at, at(.3f, .1f, .4f)), "a palm inside the box is on the face it came through");
    const auto corner = core::ChooseCargoGrip(at(.32f, .47f, .42f), {}, box, {});
    Check(corner && Near(corner->at, at(.3f, .45f, .4f)), "a corner is the end of an edge");
    Check(core::ChooseCargoGrip(at(.4f, .1f, .2f), at(.33f, .1f, .37f), box, {}).has_value(), "the glove finds the edge when the palm is farther off");

    // In the middle of a face nothing holds; the face of a small case is all edge.
    Check(!core::ChooseCargoGrip(at(.33f, .1f, .2f), {}, box, handle), "the middle of a side holds nothing");
    Check(!core::ChooseCargoGrip(at(.15f, .3f, .43f), {}, box, handle), "nor does the top away from the handle");
    Check(!core::ChooseCargoGrip(at(.33f, .1f, .335f), {}, box, handle), "just past the reach of the edge");
    Check(core::ChooseCargoGrip(at(.33f, .1f, .345f), {}, box, handle).has_value(), "just within the reach of the edge");
    const core::CargoBox small{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.06f, -.06f, -.06f}, {.06f, .06f, .06f}};
    Check(core::ChooseCargoGrip({0, 0, .1f}, {}, small, {}).has_value(), "a small case can be taken anywhere");

    // The usual case of the game is 55 x 39 cm and as thick as a hand is wide. Only its two large faces have a middle.
    const core::CargoBox flat{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.276f, -.083f, 0}, {.276f, .061f, .387f}};
    const core::Vec3 own{0, 0, .39f};
    // It lies on the ground, and his hand goes into it from the side, 8 cm deep and halfway up. The nearest face is a large one.
    const auto deep = core::ChooseCargoGrip({.196f, -.011f, .19f}, {}, flat, {});
    Check(deep && deep->by == By::Edge && std::abs(deep->at.x - .276f) < .001f, "a hand that went in by the side takes the edge there");
    Check(!core::ChooseCargoGrip({.0f, -.011f, .19f}, {}, flat, {}), "in the middle of the case there is still nothing to hold");
    Check(!core::ChooseCargoGrip({.196f, -.10f, .19f}, {}, flat, {}), "nor on the face from outside, as far from the edge");
    const auto side = core::ChooseCargoGrip({.05f, -.011f, -.02f}, {}, flat, own);
    Check(side && side->by == By::Edge, "a side that a hand spans has no middle");
    Check(!core::ChooseCargoGrip({.05f, .08f, .15f}, {}, flat, own), "its large face has one");

    Check(!core::ChooseCargoGrip(at(.45f, .1f, .4f), {}, box, {}), "an edge out of touch is not taken");
    Check(!core::ChooseCargoGrip({std::nanf(""), 0, 0}, {}, box, handle), "a corrupt palm takes nothing");
    Check(!core::ChooseCargoGrip(at(.15f, .3f, .43f), {}, box, core::Vec3{std::nanf(""), 0, 0}), "nor does it take a corrupt handle");

    // Hung again by the game's own rule, a piece stays where the hand took it.
    const auto turned = [](core::Vec3 axis, float angle) {
        return core::Quat{axis.x * std::sin(angle / 2), axis.y * std::sin(angle / 2), axis.z * std::sin(angle / 2), std::cos(angle / 2)};
    };
    const core::Pose hook{turned({0, .6f, .8f}, 1.1f), {.09f, -.02f, .01f}}, taken{turned({.8f, 0, .6f}, 2.3f), {.2f, -.31f, .12f}};
    const auto same = [](const core::Pose& a, const core::Pose& b) {
        for (const core::Vec3 p : {core::Vec3{}, core::Vec3{.5f, 0, 0}, core::Vec3{0, .5f, 0}, core::Vec3{0, 0, .5f}})
            if (!Near(core::Placed(a, {{}, p}).position, core::Placed(b, {{}, p}).position)) return false;
        return true;
    };
    Check(same(core::Placed(hook, core::StackedAsTaken(hook, taken)), taken), "the piece keeps its place and turn in the hand");
    Check(!same(core::Placed(hook, {}), taken), "and without it hangs elsewhere");
    Check(same(core::Placed(taken, core::Inverse(taken)), {}), "there and back is nowhere");
    return 0;
}
