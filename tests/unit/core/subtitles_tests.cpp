// Subtitles cut from the game's interface, and the small panel that shows them below the view.
#include "core/subtitles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "core/screen.h"

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "subtitles: %s\n", what);
    std::exit(1);
}

constexpr float kDegree = std::numbers::pi_v<float> / 180;

void Cut() {
    for (const auto [width, height] : {std::pair{3440u, 1440u}, {1920u, 1080u}, {2560u, 1600u}}) {
        const auto rect = core::SubtitleRect(width, height);
        Check(rect.left * 2 + rect.width == width, "the band is centred");
        Check(rect.top > height * 3 / 4 && rect.top + rect.height <= height && rect.height > height / 10, "near the bottom");
        Check(rect.width <= height * 6 / 5 && rect.width > height, "as wide as a screen of 16:9 lets text run, however wide this one is");
    }
    Check(core::SubtitleRect(32, 32) == core::PixelRect{}, "a picture too small holds none");
    // Run S005 (012): a line of speech with the speaker's name above it, 1430 to 2020 across and 1225 to 1324
    // down in 3440 by 1440. A second line would reach about 1385.
    const auto seen = core::SubtitleRect(3440, 1440);
    Check(seen.left <= 1430 && seen.left + seen.width >= 2020 && seen.top <= 1225 && seen.top + seen.height >= 1385,
          "it holds the speech the game drew, and room for a second line");
}

void Light() {
    core::Appear light;
    std::uint64_t now = 1000;
    Check(light.Follow(false, now) == 0, "dark at first");
    Check(light.Follow(true, now += 60) == 0.5f && light.Follow(true, now += 60) == 1, "it comes up in half a fade");
    Check(light.Follow(true, now += 500) == 1, "and stays");
    Check(light.Follow(false, now += 30) == 0.75f && light.Follow(false, now += 500) == 0, "and goes as fast");
}

core::EyePair Head(float yaw, float pitch) {
    const core::Quat turn{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}, tilt{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    const auto q = core::Multiply(turn, tilt);
    const core::Vec3 head{1, 1.6f, 2}, half = core::Rotate(q, {0.03f, 0, 0});
    return {{q, head - half}, {q, head + half}};
}

float HeadingOf(const core::Pose& panel) {
    const auto toward = core::Vec3{1, 1.6f, 2} - panel.position;
    return std::atan2(toward.x, toward.z);
}

void Place() {
    core::SubtitlePlace place;
    std::uint64_t now = 1000;
    auto panel = place.Follow(Head(0, 0), now);
    const auto toward = core::Vec3{1, 1.6f, 2} - panel.position;
    Check(std::abs(core::Length(toward) - core::SubtitlePlace::kDistance) < 1e-3f, "the panel stands at reading distance");
    Check(std::abs(std::asin(toward.y / core::Length(toward)) - core::SubtitlePlace::kBelow * kDegree) < 1e-3f &&
              std::abs(toward.x) < 1e-4f && toward.z > 0, "straight ahead, a little below the eyes");
    Check(core::Length(core::Rotate(panel.orientation, {0, 0, 1}) - toward * (1 / core::Length(toward))) < 1e-4f &&
              std::abs(core::Rotate(panel.orientation, {1, 0, 0}).y) < 1e-4f, "facing them, with its lines level");
    for (int i = 0; i < 100; ++i) panel = place.Follow(Head(8 * kDegree, -40 * kDegree), now += 11);
    Check(std::abs(HeadingOf(panel)) < 1e-4f, "a glance aside, up or down leaves it where it was");
    panel = place.Follow(Head(40 * kDegree, 0), now += 100);
    const float early = HeadingOf(panel);
    Check(early > 1 * kDegree && early < 20 * kDegree, "a turn takes it along, late");
    for (int i = 0; i < 300; ++i) panel = place.Follow(Head(40 * kDegree, 0), now += 11);
    Check(std::abs(HeadingOf(panel) - 40 * kDegree) < 1 * kDegree, "until it stands before the head again");
    for (int i = 0; i < 300; ++i) panel = place.Follow(Head(-170 * kDegree, 0), now += 11);
    Check(std::abs(std::remainder(HeadingOf(panel) + 170 * kDegree, 2 * std::numbers::pi_v<float>)) < 1 * kDegree,
          "also all the way round");

    core::SubtitlePlace screen(1.2f, 8);
    const auto closer = screen.Follow(Head(0, 0), now += 11);
    const auto to_it = core::Vec3{1, 1.6f, 2} - closer.position;
    Check(std::abs(core::Length(to_it) - 1.2f) < 1e-3f && std::abs(std::asin(to_it.y / core::Length(to_it)) - 8 * kDegree) < 1e-3f,
          "another distance and angle put it there instead");
    for (int i = 0; i < 300; ++i) panel = screen.Follow(Head(40 * kDegree, 0), now += 11);
    Check(std::abs(HeadingOf(panel) - 40 * kDegree) < 1 * kDegree, "it follows the head round as the subtitles do");
    screen.Restart();
    panel = screen.Follow(Head(-100 * kDegree, 0), now += 11);
    Check(std::abs(HeadingOf(panel) + 100 * kDegree) < 1e-4f, "restarted, it stands straight ahead of the head at once, not where it was");
}

// The player's fit moves the panel without sending it back before the head.
void Fitted() {
    core::SubtitlePlace place;
    std::uint64_t now = 1000;
    for (int i = 0; i < 10; ++i) place.Follow(Head(0, 0), now += 11);
    place.Set(2.5f, 30);
    const auto far = place.Follow(Head(8 * kDegree, 0), now += 11);
    const auto toward = core::Vec3{1, 1.6f, 2} - far.position;
    Check(std::abs(core::Length(toward) - 2.5f) < 1e-3f && std::abs(std::asin(toward.y / core::Length(toward)) - 30 * kDegree) < 1e-3f,
          "the next place has the new distance and angle");
    Check(std::abs(HeadingOf(far)) < 1e-4f, "and it did not start over: a glance aside still leaves it where it was");
    place.Set(core::SubtitlePlace::kDistance, core::SubtitlePlace::kBelow);
    const auto back = place.Follow(Head(0, 0), now += 11);
    Check(std::abs(core::Length(core::Vec3{1, 1.6f, 2} - back.position) - core::SubtitlePlace::kDistance) < 1e-3f,
          "and the standard ones bring it back");
}

}  // namespace

int main() {
    Cut();
    Light();
    Place();
    Fitted();
    return 0;
}
