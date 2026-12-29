// Turning in steps around the head, and the body that comes back under it.
#include "core/stance.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

namespace {

using core::Pose;
using core::Vec3;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "stance: %s\n", what);
    std::exit(1);
}

bool Near(Vec3 a, Vec3 b, float within = 1e-5f) { return core::Length(a - b) < within; }

constexpr float kFrame = 1.0f / 72, kHalf = 0.70710678f;

// In the world, from the middle of the body: the neutral view has turned to the right with the player.
Pose InWorld(const core::Stance& stance, const Pose& tracked) {
    const float half = -0.5f * static_cast<float>(stance.degrees()) * 3.14159265f / 180;
    const core::Quat turned{0, std::sin(half), 0, std::cos(half)};
    const auto placed = stance.Place(tracked);
    return {core::Multiply(turned, placed.orientation), core::Rotate(turned, placed.position)};
}
Vec3 Ahead(const Pose& pose) { return core::Rotate(pose.orientation, {0, 0, -1}); }
// The eyes are 10 cm ahead of the neck.
Vec3 Neck(const Pose& head) { return head.position - Ahead(head) * 0.1f; }

void Smooth() {
    const Pose first{}, head{{}, {.22f, .08f, -.13f}}, hand{{}, {.18f, -.3f, -.55f}};
    for (const int hz : {45, 90}) {
        const auto dt = 1.f / static_cast<float>(hz);
        core::Stance stance;
        stance.SetTurn(45, 90);
        stance.Update(first, 1, 0, dt);
        Check(stance.degrees() == 0, "a rate change waits for a neutral stick");
        stance.Update(first, 0, 0, dt);
        const auto neck = Neck(InWorld(stance, head)), held = InWorld(stance, hand).position;
        for (int frame = 0; frame < hz; ++frame) {
            stance.SetTurn(45, 90);  // the session supplies the fit every frame
            stance.Update(head, .65f, 0, dt);
            Check(std::abs(stance.degrees() - (frame + 1) * dt * 45) < .0001f, "half travel above the dead zone turns at half speed");
            Check(Near(Neck(InWorld(stance, head)), neck), "the neck remains fixed even when leaning off the pivot");
        }
        Check(std::abs(stance.degrees() - 45) < .0001f, "one second gives the same turn at 45 and 90 Hz");
        for (int frame = 0; frame < hz; ++frame) stance.Update(head, -.65f, 0, dt);
        Check(std::abs(stance.degrees()) < .0001f && Near(InWorld(stance, hand).position, held), "opposite turns return both hand and heading");
    }
    core::Stance stance;
    stance.SetTurn(45, 180);
    stance.Update(first, 0, 0, .01f);
    for (float axis : {.3f, -.3f, .1f, 0.f}) stance.Update(first, axis, 0, .02f);
    Check(stance.degrees() == 0, "no drift inside the dead zone");
    for (int i = 0; i < 125; ++i) stance.Update(first, 1.1f, 0, .01f);
    Check(std::abs(stance.degrees() + 135) < .0001f, "the full rate is bounded and wraps at half a turn");
    const auto held = stance.degrees();
    for (const float gap : {.11f, -1.f, std::numeric_limits<float>::infinity()}) {
        stance.Update(first, -1, 0, gap);
        stance.Update(first, -1, 0, kFrame);
        Check(stance.degrees() == held, "a bad interval does not become a catch-up spin");
        stance.Update(first, 0, 0, kFrame);
    }
    stance.Update(first, 1, 0, 0);
    stance.Update({}, 0, 0, kFrame);
    stance.Update(first, 1, 0, kFrame);
    Check(stance.degrees() == held, "a repeated tick and a lost head integrate nothing");
    stance.Update(first, 0, 0, kFrame);
    stance.Update(first, 1, 0, .005f);
    const auto partial = stance.degrees();
    Check(std::abs(partial - held - .9f) < .0001f, "a fraction of a degree reaches the camera");
    stance.Centre();
    stance.Update(first, 1, 0, kFrame);
    stance.SetTurn(60);
    stance.Update(first, 1, 0, kFrame);
    Check(stance.degrees() == partial, "recenter and switching to snap preserve the partial turn without a new push");
    stance.Update(first, 0, 0, kFrame);
    stance.Update(first, 1, 0, kFrame);
    Check(std::abs(stance.degrees() - partial - 60) < .0001f, "snap continues from the smooth heading");
}

}  // namespace

int main() {
    Smooth();
    core::Stance stance;
    const Pose first{{}, {0.5f, 0, 0.3f}}, head{{}, {0.7f, 0.1f, 0.2f}}, hand{{}, {1, -0.4f, -0.1f}};
    stance.Update(first, 0, 0, kFrame);
    Check(Near(stance.Place(first).position, {0, 0, -0.1f}), "the first head stands over the body, with the eyes ahead of its middle");
    stance.Update(head, 0, 0, kFrame);
    const auto before = InWorld(stance, head), held = InWorld(stance, hand);
    Check(Near(before.position, {0.2f, 0.1f, -0.2f}) && Near(Ahead(before), {0, 0, -1}), "then the head moves, and the body stays");

    stance.Update(head, 0.9f, 0, kFrame);
    const auto turned = InWorld(stance, head);
    Check(stance.degrees() == 45 && Near(Ahead(turned), {kHalf, 0, -kHalf}), "a push to the right turns the view to the right");
    Check(Near(Neck(turned), Neck(before)), "the player turns around the neck, also when it is not over the body");
    const auto reach = InWorld(stance, hand).position - Neck(turned);
    Check(std::abs(core::Length(reach) - core::Length(held.position - Neck(before))) < 1e-5f && reach.x > 0.45f && reach.z > -0.1f,
          "the hands turn with the head");
    for (int i = 0; i < 9; ++i) stance.Update(head, 0.9f, 0, kFrame);
    Check(stance.degrees() == 45, "a stick that is held turns once");
    stance.Update(head, 0, 0, kFrame);
    stance.Update(head, -0.9f, 0, kFrame);
    Check(stance.degrees() == 0 && Near(InWorld(stance, head).position, before.position) && Near(InWorld(stance, hand).position, held.position),
          "a push to the left undoes it");
    stance.Update({}, 0, 0, kFrame);
    stance.Update({}, 0.9f, 0, kFrame);
    stance.Update(head, 0.9f, 0, kFrame);
    Check(stance.degrees() == 0, "a push while the head is lost does not turn the player, not even later");
    stance.Update(head, 0, 0, kFrame);

    // 22 cm off: walking brings the body back, slowly, until the head only leans.
    auto last = stance.Place(head).position;
    for (int i = 0; i < 144; ++i) {
        stance.Update(head, 0, 1, kFrame);
        const auto now = stance.Place(head).position;
        Check(core::Length(now - last) <= 0.3f * kFrame + 1e-6f, "the view is moved by 0.3 m a second at most");
        last = now;
    }
    Check(std::abs(std::hypot(last.x, last.z + 0.1f) - 0.1f) < 1e-4f && last.y == head.position.y,
          "the body comes back to 10 cm under the neck, and the height is left alone");
    const Pose aside{{0, kHalf, 0, kHalf}, {0.4f, 0, 0.3f}};  // the first head, turned to the left around its neck
    core::Stance still;
    still.Update(first, 0, 0, kFrame);
    for (int i = 0; i < 144; ++i) still.Update(aside, 0, 1, kFrame);
    Check(Near(still.Place(first).position, {0, 0, -0.1f}), "a head that only turns does not move the body");
    const auto standing = stance;
    stance.Update({{{}, {-0.4f, 0, 0}}}, 0, 0, 1);
    Check(Near(stance.Place(head).position, standing.Place(head).position), "a player who stands still may lean as far as they like");
    stance.Centre();
    stance.Update(Pose{}, 0, 0, kFrame);
    Check(Near(stance.Place({}).position, {0, 0, -0.1f}), "a new neutral frame has the head over the body");

    // The player's fit sets the turn of each push, between the least and the most that a snap may be.
    for (const auto [set, turns] : {std::pair{90, 90}, {15, 15}, {200, 90}, {-3, 15}}) {
        core::Stance fitted;
        fitted.Update(first, 0, 0, kFrame);
        fitted.SetTurn(set);
        fitted.Update(first, 0.9f, 0, kFrame);
        Check(fitted.degrees() == turns, "a push turns as far as the fit says, within what a snap may be");
        fitted.Update(first, 0, 0, kFrame);
        fitted.Update(first, -0.9f, 0, kFrame);
        Check(fitted.degrees() == 0, "and a push to the left turns back the same");
    }
}
