// A piece between two hands, against a limb, and in the fingers.
#include "core/cargo_place.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#include "core/cargo_hold.h"

namespace {
using namespace core;

void Check(bool ok, const char* why, float a = 0, float b = 0) {
    if (ok) return;
    std::fprintf(stderr, "cargo place: %s (%.3f, %.3f)\n", why, a, b);
    std::exit(1);
}

Quat About(Vec3 axis, float angle) {
    const float s = std::sin(angle / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)};
}

// The usual case of the game, 55 x 14 x 39 cm, with its middle at `at`.
CargoBox Case(Vec3 at, Vec3 size = {.55f, .144f, .39f}) { return {at, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, size * -.5f, size * .5f}; }

void BothHandsTurnIt() {
    const Pose held{{}, {0, .4f, 1.2f}};
    const Vec3 right{.275f, .4f, 1.2f}, own{-.275f, 0, 0};
    const auto same = BetweenHands(held, right, own, {-.275f, .4f, 1.2f});
    Check(same && Length(same->position - held.position) < .0001f, "hands that rest leave it where it is");
    // The left hand goes up by 20 cm and the right stays: the left end goes up with it.
    const Vec3 up{-.23f, .4f, 1.4f};
    const auto turned = BetweenHands(held, right, own, up);
    Check(turned.has_value(), "it turns");
    const auto left_end = Placed(*turned, {{}, own}).position, right_end = Placed(*turned, {{}, own * -1}).position;
    Check(Length(left_end - up) < .012f && Length(right_end - right) < .012f, "about the hand that holds it", Length(left_end - up), Length(right_end - right));
    // Three centimetres too near or too far go half to each hand.
    const auto wide = BetweenHands(held, right, own, {-.305f, .4f, 1.2f});
    Check(wide && std::abs(wide->position.x + .015f) < .0001f, "it stands halfway between the hands", wide ? wide->position.x : 9);
    // No jump on the way in or out, and none as the hand moves.
    Vec3 before = held.position;
    for (float z = 1.2f; z < 1.6f; z += .01f) {
        const auto now = BetweenHands(held, right, own, {-.275f + (z - 1.2f) * .3f, .4f, z});
        if (!now) break;
        Check(Length(now->position - before) < .02f, "it never jumps between them");
        before = now->position;
    }
    Check(!BetweenHands(held, right, own, {-.45f, .4f, 1.2f}), "a hand that went away does not pull it along");
    Check(!BetweenHands(held, right, own, {.8f, .4f, 1.2f}), "nor one on the other side");
}

// The hand that pulls along the piece holds it farther on, and one that has passed its end is gone.
void AHandSlides() {
    const auto box = Case({0, .4f, 1.2f});
    const Vec3 first{.275f, .4f, 1.2f};
    Vec3 own{.035f, -.072f, .195f};
    const auto at = [&](Vec3 p) { return box.at + p; };
    Check(Length(SlidesTo(box, first, own, at(own) + Vec3{-.04f, 0, 0}) - own) < .0001f, "a little give moves nothing");
    Vec3 hand = at(own), before = own;
    for (int i = 0; i < 30; ++i) {
        hand = hand + Vec3{-.01f, 0, 0};
        own = SlidesTo(box, first, own, hand);
        Check(Length(own - before) < .03f, "it slides evenly", Length(own - before));
        before = own;
    }
    Check(own.x < -.17f && own.x > -.28f && BetweenHands({{}, box.at}, first, own, hand).has_value(), "along to where the hand is", own.x);
    for (int i = 0; i < 40; ++i) hand = hand + Vec3{-.01f, 0, 0}, own = SlidesTo(box, first, own, hand);
    Check(own.x > -.28f && !BetweenHands({{}, box.at}, first, own, hand), "and not past its end", own.x);
}

// Standing pose with arms relaxed and eyes 1.92 m above the ground.
Limbs Standing() {
    Limbs limbs;
    for (const int side : {0, 1}) {
        const float out = side ? 1.f : -1.f;
        limbs[side] = LimbNow{{out * .19f, -.05f, 1.56f}, {out * .24f, -.08f, 1.30f}, {out, 0, 0}};
    }
    return limbs;
}

void AgainstALimb() {
    const auto limbs = Standing();
    const Vec3 small{.20f, .10f, .15f};
    const auto by = [&](Vec3 at, int hand, std::optional<Limb> was = {}) { return LimbUnder(Case(at, small), limbs, hand, was); };
    Check(by({-.37f, -.05f, 1.45f}, 1) == Limb::LeftArm, "the right hand holds it to the left arm");
    Check(by({.37f, -.05f, 1.45f}, 0) == Limb::RightArm, "and the left one to the right arm");
    Check(!by({.37f, -.05f, 1.45f}, 1), "no hand reaches its own upper arm");
    Check(!by({-.44f, -.05f, 1.45f}, 1) && by({-.44f, -.05f, 1.45f}, 1, Limb::LeftArm) == Limb::LeftArm, "a place that it has is held on to a little farther");
    for (const int hand : {0, 1}) for (const float x : {-.29f, 0.f, .29f}) Check(!by({x, 0, .8f}, hand), "beside a thigh it goes to the ground");
    Check(!by({-.05f, .12f, 1.4f}, 1), "nor from an arm before the chest");

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_openings.inl"
    for (const Opening o : kOpenings) {
        auto pose = limbs;
        // The other hand was often beside the case. Its upper arm then points ahead.
        pose[1 - o.hand]->to = pose[1 - o.hand]->from + Vec3{0, .20f, -.17f};
        for (const float below : {0.f, .20f}) {
            const auto limb = LimbUnder(Case({o.x, o.ahead, 1.92f + o.up - below}), pose, o.hand, {});
            Check(!limb, "what he let go stays quiet", o.x, o.ahead);
        }
    }
#endif
}

void OffTheArm() {
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_closings.inl"
    for (const Closing c : kClosings) {
        const float out = c.hand ? -1.f : 1.f;
        const Vec3 shoulder{out * .19f, -.05f, -.36f}, bone = c.elbow - shoulder, along = bone * (1 / Length(bone));
        auto aside = Vec3{out, 0, 0} - along * Dot({out, 0, 0}, along);
        aside = aside * (1 / Length(aside));
        // A case of 12 x 26 x 26 cm, flat against the sleeve.
        const CargoBox worn{shoulder + bone * .5f + aside * .135f, aside, along, Cross(aside, along), {-.06f, -.13f, -.13f}, {.06f, .13f, .13f}};
        const auto gap = ReachesWorn(c.palm, {}, worn, true);
        Check(gap.has_value() == c.meant, c.at, CargoGap(c.palm, worn));
    }
#endif
    const auto hip = Case({.24f, 0, .95f}, {.10f, .20f, .15f});
    Check(ReachesWorn({.32f, 0, .95f}, {}, hip, false).has_value(), "at the hip a hand that touches it");
    Check(!ReachesWorn({.38f, 0, .95f}, {}, hip, false), "and not one beside it, which may want the holster");
    Check(ReachesWorn({.38f, 0, .95f}, Vec3{.31f, 0, .95f}, hip, false).has_value(), "the glove that is drawn counts too");
    Check(!ReachesWorn({std::nanf(""), 0, 0}, {}, hip, true), "a corrupt palm takes nothing");
}

void OnlyAHandThatRests() {
    LimbRest rest;
    std::uint64_t now = 1000;
    const auto feel = [&](std::optional<Limb> touched, Vec3 palm) { return rest.Feel(now += 14, touched, palm); };
    int frames = 0;
    while (!feel(Limb::LeftArm, {0, 0, 0}) && frames < 100) ++frames;
    Check(frames * 14 >= 230 && frames * 14 <= 290, "a quarter of a second at rest", static_cast<float>(frames * 14));
    Check(!feel(Limb::RightArm, {0, 0, 0}), "another limb starts afresh");
    for (int i = 0; i < 60; ++i) Check(!feel(Limb::RightArm, {0, 0, i * .012f}), "a hand that swings past does not rest");
    for (int i = 0; i < 60; ++i) Check(!feel({}, {0, 0, .72f}), "nor one away from the body");
    rest.Reset();
    Check(!rest.touched() && !feel(Limb::LeftArm, {0, 0, 0}), "and nothing is left after a reset");
}

void FingersGoRound() {
    // A right hand from above, the fingers ahead and the palm down.
    const PalmNow hand{{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, {0, 0, -1}};
    const auto free = CurlOnto(hand, Case({0, 0, 0}, {.1f, .1f, .1f}));
    Check(free.grip == 1 && free.index == 1, "with nothing there it is a fist");
    const auto flat = CurlOnto(hand, Case({0, .1f, .8f}, {.6f, .6f, .4f}));
    Check(flat.grip < .3f && flat.index < .3f, "on a large face the fingers lie flat", flat.grip, flat.index);
    // The edge that the hand took lies in its palm, and the fingers reach over it and down the side.
    const auto edge = CurlOnto(hand, Case({0, -.30f, .8f}, {.6f, .6f, .4f}));
    Check(edge.grip > .4f && edge.grip < .9f && edge.index > .4f, "over an edge they go down the side", edge.grip, edge.index);
    const auto thin = CurlOnto(hand, Case({0, -.10f, .995f}, {.6f, .2f, .01f}));
    Check(thin.grip > edge.grip, "and farther round something thin", thin.grip, edge.grip);
    const auto inside = CurlOnto(hand, Case({0, 0, 1}, {.6f, .6f, .6f}));
    Check(inside.grip == 0, "a hand that is in it stays open");

    // Fingers just under the top face of a tilted case fold back around its edge.
    const auto held = Case({0, .20f, .915f}, {.56f, .39f, .20f});
    const PalmNow tilted{{0, 0, 1.01f}, {0, std::cos(.5f), -std::sin(.5f)}, {-1, 0, 0}, {0, -std::sin(.5f), -std::cos(.5f)}};
    const auto folded = CurlOnto(tilted, held);
    Check(folded.grip > .3f && folded.index > .3f, "fingers that begin in it close round its edge", folded.grip, folded.index);

    // An edge that runs across the hand at a slant: each finger closes as far as it can by itself.
    const auto turned = About({0, 0, 1}, .6f);
    const CargoBox slant{Vec3{0, 0, .8f} + Rotate(turned, {0, -.31f, 0}), Rotate(turned, {1, 0, 0}), Rotate(turned, {0, 1, 0}), {0, 0, 1}, {-.3f, -.3f, -.2f}, {.3f, .3f, .2f}};
    const auto each = CurlOnto(hand, slant);
    const float little = each.grip + each.little, ring = each.grip + each.ring;
    Check(std::abs(little - each.index) > .1f, "the fingers do not wait for each other", little, each.index);
    Check((little - ring) * (ring - each.grip) >= 0, "and follow the edge in their order", ring, each.grip);
    Check(little >= 0 && little <= 1 && ring >= 0 && ring <= 1, "between open and closed", little, ring);
}

void OnItsSurface() {
    const auto box = Case({0, 0, 0});
    Check(Length(NearestOn({.1f, .2f, .05f}, box) - Vec3{.1f, .072f, .05f}) < .0001f, "from outside");
    Check(Length(NearestOn({.1f, .05f, .05f}, box) - Vec3{.1f, .072f, .05f}) < .0001f, "and from inside, by the nearest face");
}

}  // namespace

int main() {
    BothHandsTurnIt();
    AHandSlides();
    AgainstALimb();
    OffTheArm();
    OnlyAHandThatRests();
    FingersGoRound();
    OnItsSurface();
}
