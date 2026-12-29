#include "decima/sound_listener.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

using Axis = std::array<float, 3>;

decima::ViewFrustum At(std::array<double, 3> position, Axis right, Axis forward, Axis up) {
    decima::ViewFrustum view{};
    view.position = position;
    view.axis_right = right;
    view.axis_forward = forward;
    view.axis_up = up;
    return view;
}

void TestEyes() {
    // The game's camera looks along +Y. The player leans 10 cm to the right, 5 cm up, and looks along +X.
    const auto camera = At({100, 200, 50}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1});
    const auto eyes = At({100.1, 200, 50.05}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1});
    // The camera went on by 20 cm since that picture.
    const decima::WorldPlace place{{100, 200.2, 50}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 7};
    const auto heard = decima::ListenAt(place, camera, eyes);
    Check(heard.has_value(), "the game listens at its camera, so it can listen at the eyes");
    Check(heard->right == eyes.axis_right && heard->forward == eyes.axis_forward && heard->up == eyes.axis_up,
          "it listens in the direction of the eyes");
    const double off = std::abs(heard->position[0] - 100.1) + std::abs(heard->position[1] - 200.2) + std::abs(heard->position[2] - 50.05);
    Check(off < 1e-9 && heard->padding == 7, "from where they are now, not where they were in the last picture");

    auto scene = place;
    scene.position[0] += 5;
    Check(!decima::ListenAt(scene, camera, eyes), "a place of the scene's own choosing stays the game's");
    scene.position[0] = std::nan("");
    Check(!decima::ListenAt(scene, camera, eyes), "and so does one that is nowhere");
}

void TestEngine() {
    const decima::SoundPlace told{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};
    const auto place = decima::ReadPlace(&told);
    Check(place && place->forward == Axis{1, 3, 2} && place->up == Axis{4, 6, 5} && place->position == std::array<double, 3>{7, 9, 8},
          "the engine's numbers are read with the height last");
    Check(!decima::ReadPlace(static_cast<const decima::SoundPlace*>(nullptr)) &&
              !decima::ReadPlace(reinterpret_cast<const decima::WorldPlace*>(std::uintptr_t{0x1000})),
          "a bad address gives nothing");
}

}  // namespace

int main() {
    TestEyes();
    TestEngine();
    return 0;
}
