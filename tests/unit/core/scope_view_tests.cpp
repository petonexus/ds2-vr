// The scope's camera stays on the bullet's line wherever the head is, and the circle opens and closes with the aim button.
#include "core/scope_view.h"

#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scope view: %s\n", why);
    std::exit(1);
}
bool Near(Vec3 a, Vec3 b, float most = 1e-4f) { return Length(a - b) < most; }
Quat Turn(Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

}  // namespace

int main() {
    const BarrelLine barrel{{.02f, -.70f, -.05f}, {0, -1, 0}};  // a long gun: the barrel runs along the knuckles
    const Quat level = Turn({1, 0, 0}, 90);                      // which then point ahead
    const Pose head{{}, {0, 1.7f, 0}}, right{level, {.15f, 1.45f, -.30f}};
    const auto muzzle = right.position + Rotate(right.orientation, barrel.origin);
    const auto line = Rotate(right.orientation, barrel.forward);
    Check(Near(line, {0, 0, -1}), "the test's own barrel points ahead");

    const auto ahead = scope::From(head, right, barrel);
    Check(ahead && Near(Rotate(ahead->orientation, {0, 0, -1}), {0, 0, -1}), "a barrel along the view turns nothing");
    Check(Near(ahead->position, muzzle + line * scope::kPastMuzzle - head.position), "it stands just past the muzzle");

    // Another head, turned and leaning, looks down the same line from the same place.
    const Pose other{Multiply(Turn({0, 1, 0}, 25), Turn({1, 0, 0}, -12)), {-.1f, 1.6f, .05f}};
    const auto again = scope::From(other, right, barrel);
    Check(again.has_value(), "a turned head keeps the scope");
    const auto world = Placed(other, *again);
    Check(Near(world.position, muzzle + line * scope::kPastMuzzle), "the head does not move the scope");
    Check(Near(Rotate(world.orientation, {0, 0, -1}), line), "nor turn it");

    // The gun rolls about its own barrel, and the picture stays upright.
    const Pose rolled{Multiply(Turn(line, 40), right.orientation), right.position};
    const auto upright = scope::From(head, rolled, barrel);
    Check(upright && std::abs(Rotate(upright->orientation, {1, 0, 0}).y) < 1e-4f, "the roll of the gun stays out of the picture");

    const Pose behind{Multiply(Turn({0, 1, 0}, 120), right.orientation), right.position};
    Check(!scope::From(head, behind, barrel), "no scope for a gun that points away");
    Check(!scope::From(head, right, {barrel.origin, {0, -2, 0}}), "nor for a broken barrel");

    for (const Frustum eye : {Frustum{-1.2f, 1, -1.4f, 1.2f}, Frustum{-1.4f, 1.4f, -1, 1}}) {
        const auto field = scope::Narrow(eye);
        const float wide = field.right - field.left, high = field.up - field.down;
        Check(std::abs(wide / high - (eye.right - eye.left) / (eye.up - eye.down)) < 1e-4f, "nothing is stretched");
        Check(field.left == -field.right && field.down == -field.up, "the bullet's line is the centre");
        Check(std::abs(std::min(field.right, field.up) * scope::kZoom - scope::kCircle) < 1e-5f, "the circle just fits");
    }

    scope::Hold hold;
    using Gun = scope::Hold::Gun;
    const Gun aimed{true, true, barrel}, lowered{true, false, barrel}, silent{true, false, {}}, gone{};
    Check(!hold.Follow(aimed, .5f, 0, false, 1000), "a light squeeze does not open it");
    Check(!hold.Follow({true, true, {}}, .9f, 0, false, 1005) && !scope::Hold().Follow({true, true, {}}, .9f, 0, false, 1010), "nor does an unknown barrel");
    Check(!hold.Follow(lowered, .9f, 0, false, 1015), "nor a gun that the game does not aim");
    Check(hold.Follow(aimed, .9f, 0, false, 1020), "the grip opens it");
    // The game goes into its own scope and tells neither its aim nor the muzzle from there on, for as long as he aims.
    for (std::uint64_t at = 1031; at < 6000; at += 11) Check(hold.Follow(silent, .5f, 0, true, at), "it stays open while the button is held");
    Check(hold.line() && Near(hold.line()->origin, barrel.origin), "along the last barrel known");
    Check(hold.Follow(gone, .9f, 0, true, 6050), "a few frames without the hand keep it");
    Check(!hold.Follow(gone, .9f, 0, true, 6200) && !hold.line(), "a gun that left the hand closes it");
    Check(hold.Follow(aimed, 0, .9f, false, 6210), "the left trigger opens it too");
    Check(hold.Follow(aimed, 0, .3f, true, 6220), "after letting go it waits for the game to leave its own scope");
    Check(!hold.Follow(aimed, 0, .3f, false, 6230) && !hold.line(), "and then closes at once and forgets the barrel");

    // What is marked stands in the circle where the enlarged picture has it.
    scope::Marks marks;
    const Pose eye{{0, .3826834f, 0, .9238795f}, {2, 1, 3}};  // turned to the left by 45 degrees
    const auto out = [&](float right, float up) { return eye.position + Rotate(eye.orientation, Vec3{right, up, -1} * 50); };
    marks.Add(eye, out(0, 0));
    marks.Add(eye, out(.045f, .0225f));
    Check(marks.count == 2 && marks.at[0] == std::array{0.f, 0.f}, "the middle of the view is the middle of the circle");
    Check(std::abs(marks.at[1][0] - .5f) < .01f && std::abs(marks.at[1][1] - .25f) < .01f, "four times as far from it as without the circle");
    marks.Add(eye, out(.10f, 0));
    marks.Add(eye, eye.position + Rotate(eye.orientation, Vec3{0, 0, 50}));
    Check(marks.count == 2, "nothing past the rim, and nothing behind him");
    scope::Marks calm;
    calm.Add(eye, out(.0001f, 0));
    Check(calm.at[0] == marks.at[0], "a tremor moves nothing");
    for (int i = 0; i < 40; ++i) marks.Add(eye, out(0, 0));
    Check(marks.count == scope::Marks::kMost, "and no more than there is room for");

    constexpr auto lit = scope::Jump::kLightMs;
    scope::Jump jump;
    Check(jump.Light(false, false, 5000) == 1, "without a scope nothing is dimmed");
    Check(jump.Light(true, false, 5030) == 0, "the first picture through the scope is black");
    const float half = jump.Light(true, false, 5030 + lit / 2);
    Check(half > .4f && half < .6f, "it opens from black");
    Check(jump.Light(true, false, 5030 + lit) == 1 && jump.Light(true, false, 9000) == 1, "and stays clear");
    Check(jump.Light(false, false, 9030) == 0 && jump.Light(false, false, 9030 + lit) == 1, "the way back is black first too");
    Check(jump.Light(true, false, 9500) == 0 && jump.Light(false, false, 9520) == 0, "an aim that ends at once does not flash");
    Check(jump.Light(false, true, 9530) == 1 && jump.Light(false, false, 9540) == 1, "a menu is not dimmed, nor what follows it");
}
