// What the game draws and what the headset shows while the player looks through a scope.
#include "ds2/scope.h"

#include <cstdio>
#include <cstdlib>

#include "decima/eye_pair.h"
#include "decima/head_view.h"
#include "ds2/vr_lens.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scope: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    Check(decima::HasScope(24) && decima::HasScope(27) && !decima::HasScope(23) && !decima::HasScope(28) && !decima::HasScope(0),
          "the sniper rifles and no other gun");

    xr::StereoFrame frame{};
    frame.views[0].pose = {{0, 0, 0, 1}, {-.032f, 1.7f, 0}};
    frame.views[1].pose = {{0, 0, 0, 1}, {.032f, 1.7f, 0}};
    const ds2::EyeLens wide{{core::Frustum{-1.3f, 1, -1.4f, 1.1f}, core::Frustum{-1, 1.3f, -1.4f, 1.1f}}, .064f};

    xr::ControllerFrame hands{};
    hands.focused = true;
    hands.input.right.squeeze = 1;
    hands.pose.right.grip = {true, true, {{.7071068f, 0, 0, .7071068f}, {.15f, 1.45f, -.3f}}};
    const auto barrel = [](std::uint16_t) { return std::optional(core::BarrelLine{{0, -.7f, 0}, {0, -1, 0}}); };
    using Gate = ds2::ScopeGate;

    Check(!Gate::Begins(.04f, 1, true), "in the game's own scope no new head takes its lens for the wide one");
    Check(Gate::Begins(.04f, 1, false) && Gate::Begins(.56f, 1, true) && Gate::Begins(.04f, 0, true),
          "another gun, a lens a little narrower and the first head of all do begin");
    Gate other;
    other.Lens(.04f, 1000);
    Check(!other.Narrow(1000) && other.Allows(1500), "without such a gun in the hand no lens is a scope's");

    Gate gate;
    gate.Carry(true);
    Check(gate.Lens(.56f, 1000) == .56f && !gate.Narrow(1000) && gate.Allows(1000), "the zoom of any other gun is no scope");
    gate.Lens(.04f, 1010);
    Check(gate.Narrow(1010) && gate.Allows(1010 + Gate::kEnterMs), "the game may narrow its lens a little before the circle");
    for (std::uint64_t at = 1020; at < 1400; at += 10) gate.Lens(.04f, at);
    Check(!gate.Allows(1400), "but without the circle nobody sees the game's own scope with two eyes");
    Check(!gate.Showing(1400), "a narrow native lens alone cannot identify an active scoped hand");
    gate.Open(1410);
    Check(gate.Showing(1410) && gate.Showing(1410 + Gate::kFreshMs) && !gate.Showing(1411 + Gate::kFreshMs) &&
          !gate.Showing(1409), "ammo observations require a fresh scope, not the transition grace period");
    gate.Carry(false);
    Check(!gate.Showing(1411), "the scope closes for observation as soon as the scoped gun is gone");
    gate.Carry(true);
    Check(gate.Allows(1410) && gate.Allows(1410 + Gate::kLeaveMs), "with it, and shortly after it, the pair goes on");
    for (std::uint64_t at = 1420; at <= 1410 + Gate::kLeaveMs; at += 10) gate.Lens(.04f, at);
    Check(!gate.Allows(1411 + Gate::kLeaveMs), "a game that stays in its scope longer loses the pair");
    Check(!gate.Narrow(2000) && gate.Allows(2000), "an old reading says nothing");

    {
        ds2::Scope looks;
        looks.Choose();
        core::Pose head{{0, 0, 0, 1}, {0, 1.7f, 0}};
        xr::ControllerFrame open_hands{};
        open_hands.focused = true;
        open_hands.input.left.active = open_hands.input.right.active = true;
        for (int i = 0; i < 3; ++i) looks.LookFar(true, head, {}, core::MarkOffer::Ready, open_hands, 1'000'000'000 + i * 11'000'000, 1000 + i * 11u);
        frame.view_serial = 77;
        Check(looks.hint() && looks.Drawn(frame, wide).from.has_value(), "he looks far");
        const auto gaze = looks.GazeOf(77);
        Check(gaze && core::Length(gaze->position - core::Vec3{0, 1.7f, -core::scope::kPastHand}) < .002f && !looks.GazeOf(78) && !looks.GazeOf(0),
              "the circle of that picture looks from ahead of the head that it was drawn for");
        frame.view_serial = 0;

        ds2::Scope pushed;
        int heard = 0;
        std::uint64_t at = 1000;
        const auto push = [&](float from, float to) {
            for (int i = 1; i <= 16; ++i, at += 11) {
                const float ahead = from + (to - from) * static_cast<float>(i) / 16;
                open_hands.pose.left.grip = {true, true, {{0, 0, 0, 1}, {-.09f, 1.67f, -ahead}}};
                open_hands.pose.right.grip = {true, true, {{0, 0, 0, 1}, {.09f, 1.67f, -ahead}}};
                heard += pushed.HearPushes(true, head, open_hands, at);
                pushed.LookFar(true, head, {}, core::MarkOffer::None, open_hands, static_cast<XrTime>(at) * 1'000'000, at);
            }
        };
        push(.13f, .13f), push(.13f, .43f), push(.43f, .15f);
        Check(!heard && !pushed.looks_far(), "one move of both open hands opens nothing");
        push(.15f, .43f);
        Check(heard == 1 && pushed.looks_far(), "the second one opens the circle");
        push(.43f, .15f), push(.15f, .43f), push(.43f, .15f), push(.15f, .43f);
        Check(heard == 1 && pushed.looks_far(), "it stays open meanwhile");
        open_hands.input.right.primary = true;
        push(.43f, .43f);
        Check(!pushed.looks_far(), "and a button shuts it");
    }

    ds2::Scope scope;
    scope.Follow(23, 23, barrel, hands, 1'000'000'000, 1000);
    Check(!scope.open() && !scope.Drawn(frame, wide).from && ds2::SameLens(scope.Drawn(frame, wide), wide), "another gun changes nothing");

    ds2::g_scope_gate.Carry(true);
    for (std::uint64_t at = 600; at <= 1000; at += 50) ds2::g_scope_gate.Lens(.04f, at);
    Check(!ds2::g_scope_gate.Allows(1000), "the game is in its own scope");
    scope.Follow(24, 24, barrel, hands, 1'011'000'000, 1011);
    Check(ds2::g_scope_gate.Allows(1011), "the open scope lets the pair of eyes go on");
    const auto drawn = scope.Drawn(frame, wide);
    Check(scope.open() && drawn.from.has_value(), "the grip opens the scope");
    Check(drawn.separation == 0 && drawn.fields[0].right == drawn.fields[1].right, "both eyes get one and the same picture");

    // The game's own check of a pair takes it, and the camera looks along the barrel from past its end.
    decima::ViewFrustum head{};
    head.axis_right = {1, 0, 0}, head.axis_forward = {0, 1, 0}, head.axis_up = {0, 0, 1};
    head.near_plane = .2f, head.far_plane = 4000;
    const auto moved = decima::TransformView(head, *drawn.from);
    Check(moved && std::abs(moved->position[1] - 1.1) < 1e-3 && std::abs(moved->position[2] + .25) < 1e-3, "it stands past the muzzle");
    Check(decima::BuildEyePair(*moved, {}, drawn.fields).has_value(), "the pair of eyes is accepted");

    const auto shown = ds2::Scope::Shown(drawn);
    Check(std::abs(shown.fields[0].up - drawn.fields[0].up * core::scope::kZoom) < 1e-6f, "the headset shows it larger");
    Check(ds2::Scope::Shown(wide).fields[0].up == wide.fields[0].up, "and the world as it is");

    xr::DrawnEyes eyes{ds2::Angles(shown), std::array{frame.views[0].pose, frame.views[1].pose}};
    const auto ring = ds2::Scope::RingFor(eyes);
    const float half = ring.plane.width / 2 / 20;
    Check(half > shown.fields[0].right && half > shown.fields[0].up, "the black reaches past every edge of the picture");
    Check(ring.radius * half < std::min(shown.fields[0].right, shown.fields[0].up), "and the circle stays inside it");

    // For the frames that the mod makes itself, a turn of the head moves nothing in the circle, and the world is another place.
    const ds2::OwnFrames::Head seen{*eyes.poses, eyes.fov, 7};
    const auto inside = ds2::Scope::Still(seen);
    Check(inside.epoch != seen.epoch && ds2::Scope::Still(seen).epoch == inside.epoch, "no frame is made between the world and the scope");
    Check(inside.poses[0].position.y == 0 && inside.poses[0].position.x == inside.poses[1].position.x && inside.poses[1].orientation.w == 1,
          "the head stands still in the scope");
    Check(std::abs(std::tan(inside.fov[1].angleUp) - drawn.fields[1].up) < 1e-5f, "and sees what the game drew");

    scope.Took(true, false, 2000);
    Check(scope.shown() && scope.light() == 0, "the first picture of the scope is black");
    scope.Took(true, false, 2200);
    Check(scope.shown() && scope.light() == 1, "and the next ones are not");
    scope.Took(true, true, 2210);
    Check(!scope.shown() && scope.light() == 1, "a flat picture has no circle and no light of the scope's");

    // A shaking hand is steadied, and the raw hand is back when the scope closes.
    const auto still = hands.pose.right.grip.pose.position;
    hands.pose.right.grip.pose.position.x = still.x + .002f;
    scope.Follow(24, 0, barrel, hands, 1'022'000'000, 1022);
    Check(hands.pose.right.grip.pose.position.x < still.x + .0015f, "the tremor of the hand is damped");
    hands.input.right.squeeze = 0;
    hands.pose.right.grip.pose.position.x = still.x + .002f;
    scope.Follow(24, 0, barrel, hands, 1'200'000'000, 1200);
    Check(!scope.open() && hands.pose.right.grip.pose.position.x == still.x + .002f, "without a scope the hands are left alone");

    // A gun that is lowered for its magazine is none to the scope, although the button is held and the game's lens still narrow.
    ds2::Scope held;
    hands.input.right.squeeze = 1;
    held.Follow(24, 24, barrel, hands, 3'012'000'000, 3012);
    Check(held.open(), "open before the last round");
    ds2::g_scope_gate.Lens(.04f, 3200);
    held.Follow(0, 0, barrel, hands, 3'200'000'000, 3200);
    Check(!held.open(), "the circle does not hide the hand that brings the magazine");

    // Without a gun: the same circle, turned by the head, from ahead of the hand that is held before the eyes.
    ds2::Scope spyglass;
    xr::ControllerFrame eye{};
    eye.focused = eye.input.left.active = eye.input.right.active = true;
    eye.pose.left.grip = {true, true, {{0, 0, 0, 1}, {-.2f, 1, 0}}};
    eye.pose.right.grip = {true, true, {{0, 0, 0, 1}, {0, 1.7f, -.15f}}};
    auto offer = core::MarkOffer::Ready;  // it says nothing to a closed hand
    bool marked = false;
    const auto look = [&](xr::ControllerFrame frame_now, std::uint64_t ms) {
        spyglass.Follow(0, 0, barrel, frame_now, static_cast<XrTime>(ms * 1'000'000), ms);
        marked = spyglass.LookFar(true, core::HeadFromEyes(xr::ToEyes(frame.views)), {true, true}, offer, frame_now,
                                  static_cast<XrTime>(ms * 1'000'000), ms);
        return frame_now;
    };
    look(eye, 5000);
    Check(!spyglass.looks_far() && ds2::SameLens(spyglass.Drawn(frame, wide), wide), "an open hand looks at the world as it is");
    eye.input.right.squeeze = eye.input.right.trigger = 1;
    for (std::uint64_t at = 5011; at < 5300; at += 11) {
        const auto left_over = look(eye, at);
        Check(!left_over.input.right.squeeze && !left_over.input.right.trigger, "a hand at the eyes holds no strap, from its first frame on");
        Check(!marked, "nor does its trigger mark");
    }
    const auto spy = spyglass.Drawn(frame, wide);
    Check(spyglass.looks_far() && !spyglass.open() && spy.from && spy.separation == 0, "the closed one opens the circle");
    Check(std::abs(spy.from->orientation.w - 1) < 1e-5f && std::abs(spy.from->position.z + core::scope::kPastHand) < 1e-5f && spy.from->position.z < -.30f,
          "along the head, from past the hand");
    Check(spyglass.TakeTicks()[1].amplitude > 0 && !spyglass.TakeTicks()[1].amplitude, "that hand feels it once");
    spyglass.Took(true, false, 5300);
    Check(spyglass.shown() && !spyglass.aims() && !spyglass.hint(), "a circle with no cross, which the hand closes");
    eye.input.right.squeeze = eye.input.right.trigger = 0;
    look(eye, 5311);
    Check(!spyglass.looks_far() && !spyglass.Drawn(frame, wide).from, "and the open hand gives the world back");
    spyglass.Choose();
    look(eye, 5322);
    look(eye, 5333);
    Check(spyglass.looks_far() && spyglass.hint(), "from the wheel it stays, and says how it ends");
    for (std::uint64_t at = 5344; at < 5600; at += 11) look(eye, at);
    eye.input.right.trigger = 1;  // #154
    Check(!look(eye, 5600).input.right.trigger && marked && spyglass.marks() && spyglass.looks_far(),
          "the trigger marks and does nothing else, and the circle stays");
    look(eye, 5611);
    Check(!marked && spyglass.looks_far(), "once for each pull");
    eye.input.right.trigger = 0;
    look(eye, 5622);
    eye.input.left.primary = true;
    Check(!look(eye, 5633).input.left.primary && !spyglass.looks_far(), "X closes it and does nothing else");
    eye.input.left.primary = false;
    offer = core::MarkOffer::None;
    look(eye, 5644);
    spyglass.Choose();
    for (std::uint64_t at = 5655; at < 6000; at += 11) look(eye, at);
    eye.input.right.trigger = 1;
    Check(!look(eye, 6000).input.right.trigger && !marked && !spyglass.looks_far(), "with nothing offered the trigger closes it, as before");
}
