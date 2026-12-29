// The hands lie on an edge that stays in the world, however the body moves, and only while the game would climb it.
#include "ds2/ledge_hands.h"

#include <cmath>
#include <cstdio>
#include <string>

#include "core/body_request.h"

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ledge hands: %s\n", why);
    ++failures;
}

bool Near(core::Vec3 a, core::Vec3 b, float metres = .002f) { return core::Length(a - b) < metres; }

// A player who stands on a slope of the world, turned by an angle, half a metre from a wall that looks at him.
struct Climber {
    decima::BodyFrame body{{1520, -340, 25}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    ds2::ArmAnchor anchor{{0, .10f, 1.65f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    std::optional<decima::HandState> held = decima::HandState{.action = 1};
    std::optional<decima::StepUp> offer;
    ds2::GripPoses grips{core::Pose{{}, {-.2f, -.3f, -.35f}}, core::Pose{{}, {.2f, -.3f, -.35f}}};
    ds2::LedgeHands ledge;
    unsigned holding = 0;
    std::uint64_t now = 5000;

    explicit Climber(float heading = 0) {
        body.right = {std::cos(heading), std::sin(heading), 0};
        body.forward = {-std::sin(heading), std::cos(heading), 0};
        offer = decima::StepUp{World({0, .55f, 1.35f}), body.forward * -1.f};
        Frame();
    }
    std::array<double, 3> World(core::Vec3 model) const {
        const auto v = body.right * model.x + body.forward * model.y + body.up * model.z;
        return {body.position[0] + v.x, body.position[1] + v.y, body.position[2] + v.z};
    }
    void Frame(int passed = 11) {
        now += passed;
        ledge.Follow(offer, held, body, anchor, grips, holding, now);
    }
    // The place of a drawn hand in the world, from the middle of the edge.
    core::Vec3 Drawn(std::size_t side) const {
        const auto at = ledge.handles()[side]->position;
        const auto model = anchor.eyes + anchor.right * at.x + anchor.up * at.y + anchor.back * at.z;
        const auto world = World(model), edge = offer->edge;
        return {static_cast<float>(world[0] - edge[0]), static_cast<float>(world[1] - edge[1]), static_cast<float>(world[2] - edge[2])};
    }
};

void WhereTheEdgeIs() {
    for (const float heading : {0.f, .7f, 2.4f, -1.9f}) {
        const Climber c(heading);
        Check(c.ledge.ledge() && Near(c.ledge.ledge()->at, {0, -.30f, -.45f}), "the edge is in front of the eyes, as a grip is said");
        Check(std::abs(std::abs(c.ledge.ledge()->along.x) - 1) < .001f, "and runs across");
        for (const std::size_t side : {0u, 1u}) {
            const auto& hand = c.ledge.handles()[side];
            Check(hand && Near(hand->position, {side ? .2f : -.2f, -.32f, -.47f}), "each hand has the corner before it in its hollow");
            if (!hand) continue;
            // OpenXR: a flat hand leaves the grip along -Y, and its palm faces +X on the left and -X on the right.
            const float tilt = ds2::HookedBy(-.32f), c_ = std::cos(tilt), s_ = std::sin(tilt);
            Check(Near(core::Rotate(hand->orientation, {0, -1, 0}), {0, s_, -c_}), "the fingers go up and over it");
            Check(Near(core::Rotate(hand->orientation, {side ? -1.f : 1.f, 0, 0}), {0, -c_, -s_}), "with the palm on the rock");
            Check(Near(core::Rotate(hand->orientation, {0, 0, -1}), {side ? -1.f : 1.f, 0, 0}), "and the thumbs inside");
        }
        core::Json reply;
        reply.Add("ok", true).Add("weapon", false).Add("vehicle", false);
        c.ledge.Say(reply);
        const auto read = core::LedgeBefore(reply.Text());
        Check(read && Near(read->at, c.ledge.ledge()->at) && !read->climbing, "the reply says it to the controllers' side");
        Check(c.ledge.Report().find("\"last_above_feet_m\": 1.35") != std::string::npos, "and the report how high it is");
    }
}

// Under an edge over the head the palm is on the face of the rock, and on one at the hips it is nearly on top.
void TheHandHooksWhatIsHigh() {
    constexpr float kDegree = .0174533f;
    Check(ds2::HookedBy(.85f) > 70 * kDegree && ds2::HookedBy(.10f) > 70 * kDegree, "an edge over the eyes is hung on");
    Check(ds2::HookedBy(-.60f) < 30 * kDegree && ds2::HookedBy(-1.2f) < 30 * kDegree, "one at the hips is leant on");
    Check(ds2::HookedBy(-.25f) > 45 * kDegree && ds2::HookedBy(-.25f) < 55 * kDegree, "with all between");
    Climber c;
    c.holding = 1;
    c.Frame();
    core::Vec3 last = core::Rotate(c.ledge.handles()[0]->orientation, {0, -1, 0});
    for (int i = 0; i < 90; ++i) {
        c.body.position[2] += .012;
        c.Frame();
        const auto fingers = core::Rotate(c.ledge.handles()[0]->orientation, {0, -1, 0});
        Check(fingers.y <= last.y + .001f && Near(fingers, last, .04f), "on the way up the wrist rolls over it without a jump");
        last = fingers;
    }
    Check(last.y < .45f, "until the palm pushes from above");
}

void AHeldHandStays() {
    Climber c(.7f);
    c.holding = 2;
    c.Frame();
    const auto placed = c.Drawn(1);
    c.grips[1]->position = {-.1f, -.50f, -.30f};
    c.grips[0]->position.x = -.05f;
    c.body.position = {1520.1, -340.05, 25.2};  // the body moves under him
    c.Frame();
    Check(Near(c.Drawn(1), placed), "a hand on the edge stays on its place in the world");
    Check(!Near(c.Drawn(0), placed, .05f), "the free one keeps the place before it");
}

void TheClimb() {
    Climber c;
    c.holding = 3;
    c.Frame();
    const auto placed = c.Drawn(0);
    c.offer.reset();
    c.Frame(100);
    Check(c.ledge.ledge() && !c.ledge.ledge()->climbing, "the offer ends with the press, a little before the climb");
    c.held->action = 22;
    const auto edge = Climber().offer;
    for (int i = 0; i < 60; ++i) c.body.position[2] += .02, c.Frame(16);
    Check(c.ledge.ledge() && c.ledge.ledge()->climbing, "the climb goes on without an offer");
    c.offer = edge;
    Check(Near(c.Drawn(0), placed), "and the hand stays where it took the edge");
    c.offer.reset();
    c.held->action = 1;
    c.Frame(700);
    Check(!c.ledge.ledge() && !c.ledge.handles()[0], "up there the edge is gone");
    c.held->action = 22;
    c.Frame();
    Check(!c.ledge.ledge(), "a climb that no hand was offered has none");
}

void NothingToHold() {
    const auto after = [](auto way) {
        Climber c;
        way(c);
        c.Frame();
        return c.ledge.ledge().has_value() || c.ledge.handles()[0] || c.ledge.handles()[1];
    };
    Check(after([](Climber&) {}), "the plain edge");
    Check(!after([](Climber& c) { c.held.reset(); }), "an unknown player");
    Check(!after([](Climber& c) { c.held->action = 14; }), "a ride");
    Check(!after([](Climber& c) { c.held->action = 13; }), "a jump");
    Check(!after([](Climber& c) { c.offer.reset(), c.Frame(1100); }), "an offer that is over");
    Climber gone;  // the game takes it back and gives it again: the light stays, and a pull waits for the next offer
    gone.offer.reset();
    gone.Frame(200);
    Check(gone.ledge.ledge() && gone.ledge.ledge()->offered, "an offer that drops out for a moment");
    gone.Frame(500);
    Check(gone.ledge.ledge() && !gone.ledge.ledge()->offered && !gone.ledge.handles()[0], "after that the edge is shown and not offered");
    Climber armed;
    armed.held->flags[98 / 32] |= 1u << (98 % 32);
    armed.Frame();
    Check(armed.ledge.ledge() && armed.ledge.handles()[0] && !armed.ledge.handles()[1],
          "a weapon hides no edge, and its hand comes to it once the weapon has gone");
    Climber c;
    c.held->cargo[0] = true;
    c.Frame();
    Check(!c.ledge.handles()[0] && c.ledge.handles()[1], "a hand with a piece of cargo takes no edge");
}

}  // namespace

int main() {
    WhereTheEdgeIs();
    TheHandHooksWhatIsHigh();
    AHeldHandStays();
    TheClimb();
    NothingToHold();
    return failures ? 1 : 0;
}
