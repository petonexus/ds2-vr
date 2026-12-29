// A scene through the eyes of his character: where they stand, what never turns them, and when they are not his.
#include "ds2/scene_eyes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "ds2/scene_self.h"

namespace {

using ds2::SceneEyes;
using ds2::SceneWay;
constexpr std::uint64_t kStep = 33, kBegan = 60'000;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene eyes: %s\n", why);
    std::exit(1);
}

bool Near(double a, double b, double off = 1e-3) { return std::abs(a - b) < off; }

decima::ViewFrustum Film(double x) { return {{x, 0, 1.6}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, .3f, 1000, .2f, -.2f, -.3f, .3f, 0}; }

// His body in a scene: the head at `x`, turned to the left in degrees and bent down.
decima::SceneBody His(double x, float left = 0, float bent = 0, double height = 1.6) {
    const float a = left * std::numbers::pi_v<float> / 180, b = bent * std::numbers::pi_v<float> / 180;
    const core::Vec3 right{std::cos(a), std::sin(a), 0}, level{-std::sin(a), std::cos(a), 0}, up{0, 0, 1};
    return {nullptr, true, false, decima::SceneBody::Trunk{{x, 5, height}, right, level * std::cos(b) - up * std::sin(b), level * std::sin(b) + up * std::cos(b)}};
}

bool Faces(const decima::ViewFrustum& view, float left) {
    return Near(view.axis_forward[0], -std::sin(left * std::numbers::pi / 180)) && Near(view.axis_forward[1], std::cos(left * std::numbers::pi / 180)) &&
           view.axis_forward[2] == 0 && view.axis_up == std::array{0.f, 0.f, 1.f};
}

void Stands() {
    SceneEyes eyes;
    auto seen = eyes.Follow(Film(3), His(0, 40, 20), true, kBegan);
    Check(seen && seen->way == SceneWay::Eyes && seen->moved && seen->light == 0, "his eyes come out of the dark");
    Check(Faces(seen->view, 40), "upright, and the way of his chest");
    Check(std::hypot(seen->view.position[0], seen->view.position[1] - 5, seen->view.position[2] - 1.6) < .15, "in his head");
    const auto place = seen->view.position;
    // The film cuts around him, and he turns and bows: nothing of it turns the world.
    std::uint64_t now = kBegan;
    for (int shot = 0; shot < 20; ++shot) {
        for (int i = 0; i < 20; ++i) {
            now += kStep;
            const bool cut = !i;
            seen = eyes.Follow(Film(shot % 2 ? 3 : -6), His(0, 40 + shot * 9.f, 20), cut, now);
            Check(seen && Faces(seen->view, 40) && seen->moved == cut, "it never turns by itself, and a cut only ends what leads from picture to picture");
            Check(seen->light == 1 || now - kBegan < ds2::SceneStand::kInMs, "nor is a cut dark");
        }
    }
    Check(std::hypot(seen->view.position[0] - place[0], seen->view.position[1] - place[1]) < .25, "and he stands where he stood");
}

void Walks() {
    SceneEyes eyes;
    eyes.Follow(Film(3), His(0), true, kBegan);
    // 1.4 m a second, and 5 cm up and down with each step.
    double most = 0, up = 0, down = 9;
    std::uint64_t t = kStep;
    for (; t < 6000; t += kStep) {
        const double x = 1.4 * static_cast<double>(t) / 1000, step = .025 * std::sin(static_cast<double>(t) / 1000 * 4 * std::numbers::pi);
        const auto seen = eyes.Follow(Film(3), His(x, 0, 0, 1.6 + step), false, kBegan + t);
        Check(seen && !seen->moved, "a walk is no new place");
        most = std::max(most, std::abs(seen->view.position[0] - x));
        if (t > 1000) up = std::max(up, seen->view.position[2]), down = std::min(down, seen->view.position[2]);
    }
    Check(most < .10, "the eyes go along with the head");
    Check(up - down < .025, "without most of its steps");
    const auto there = eyes.Follow(Film(3), His(-12, 120), false, kBegan + t);
    Check(there && there->moved && there->light == 0 && Faces(there->view, 120) && Near(there->view.position[2], 1.6 + SceneEyes::kOver), "put somewhere else, he is there out of the dark, and faces anew");
}

void NotHis() {
    SceneEyes eyes;
    Check(!eyes.Follow(Film(3), {}, true, kBegan), "without a body there are no eyes");
    auto loose = His(0);
    loose.bound = false;
    Check(!eyes.Follow(Film(3), loose, true, kBegan), "nor in one that the scene does not move");
    auto hidden = His(0);
    hidden.hidden = true;
    Check(!eyes.Follow(Film(3), hidden, true, kBegan), "or hides");
    auto headless = His(0);
    headless.trunk.reset();
    Check(!eyes.Follow(Film(3), headless, true, kBegan) && !eyes.Follow(Film(3 + SceneEyes::kComes), His(0), true, kBegan), "or films far from him");
    // He comes into a shot that is under way.
    std::uint64_t now = kBegan;
    for (; now < kBegan + SceneEyes::kSureMs; now += kStep) Check(!eyes.Follow(Film(3), His(0), false, now), "in the middle of a shot it takes a moment");
    Check(eyes.Follow(Film(3), His(0), false, now += kStep).has_value(), "and then they are his");
    Check(eyes.Follow(Film(30), His(0), false, now += kStep).has_value() && !eyes.Follow(Film(3 + SceneEyes::kGoes), His(0), true, now += kStep), "a wide shot keeps him, and one of elsewhere does not");
    const auto back = eyes.Follow(Film(3), His(0), true, now += kStep);
    Check(back && back->moved && back->light == 0, "back at a cut, out of the dark");
}

// A pose that was lost for a moment is that of the reading before.
void Held() {
    SceneEyes eyes;
    eyes.Follow(Film(3), His(0, 40), true, kBegan);
    auto held = His(0, 40);
    held.held = true;
    const auto on = eyes.Follow(Film(3), held, false, kBegan + kStep);
    Check(on && !on->moved && Faces(on->view, 40), "a pose that was lost for a moment changes nothing within a shot");
    Check(!eyes.Follow(Film(3), held, true, kBegan + 2 * kStep), "and across a cut nobody knows where he is");
}

void Head() {
    const auto body = His(0);
    const std::array<double, 3> close{.3, 5, 1.6}, edge{.55, 5, 1.6}, far{2, 5, 1.6};
    Check(ds2::HeadInTheWay(body, close, false) && !ds2::HeadInTheWay(body, far, false) && !ds2::HeadInTheWay(body, {}, true) && !ds2::HeadInTheWay({}, close, true),
          "a head is left out for eyes that would be in it, and for nothing else");
    Check(!ds2::HeadInTheWay(body, edge, false) && ds2::HeadInTheWay(body, edge, true), "and does not come and go at the edge");
}

}  // namespace

int main() {
    Stands();
    Walks();
    NotHis();
    Held();
    Head();
    std::puts("scene eyes: all passed");
}
