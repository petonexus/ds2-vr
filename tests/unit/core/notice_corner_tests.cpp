// The game's notices in the corner of the view.
#include "core/notice_corner.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "core/sensor_words.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "notice corner: %s\n", why);
    std::exit(1);
}

core::EyePair Eyes(float turn = 0) {  // radians to the left
    const core::Quat look{0, std::sin(turn / 2), 0, std::cos(turn / 2)};
    const auto side = core::Rotate(look, {.032f, 0, 0});
    const core::Vec3 head{0, 1.7f, 0};
    return {core::Pose{look, head - side}, core::Pose{look, head + side}};
}

constexpr float kDegrees = 180 / std::numbers::pi_v<float>;
float LeftOf(const core::Pose& pose) { return std::atan2(-pose.position.x, -pose.position.z) * kDegrees; }
float AboveOf(const core::Pose& pose) {
    return std::atan2(pose.position.y - 1.7f, std::hypot(pose.position.x, pose.position.z)) * kDegrees;
}

void Band() {
    for (const auto [width, height] : {std::pair{2560u, 1440u}, {3584u, 2016u}, {3440u, 1440u}}) {
        const auto band = core::NoticeRect(width, height);
        const auto in = [&](float across, float down) {  // shares of a picture of 16 to 9, from its left edge
            const float x = across * height * 16 / 9, y = down * height;
            return x >= band.left && x < band.left + band.width && y >= band.top && y < band.top + band.height;
        };
        Check(in(.04f, .49f) && in(.24f, .62f), "the notices of his recording lie in the band");
        Check(in(.4f, .5f) && in(.05f, .44f), "with room for a longer one, and for one over it");
        Check(in(.05f, .67f) && !in(.42f, .69f), "seven lines of them, and not the first prompt beside cargo");
        const auto subtitles = core::SubtitleRect(width, height);
        Check(band.top + band.height <= subtitles.top, "and none of the subtitles");
        Check(band.left + band.width <= width && band.top + band.height <= height, "all of it is in the picture");
    }
    Check(!core::NoticeRect(32, 32).width, "a picture that holds none");
}

void Place() {
    const auto band = core::NoticeRect(2560, 1440);
    // The common one: 4 to 24 % across, 49 to 62 % down.
    const core::PixelRect box{102, 706 - band.top, 512, 187};
    core::NoticeCorner corner;
    std::uint64_t now = 1000;
    Check(!corner.Follow(Eyes(), now, false, 0, {}, 0), "nothing without a notice");
    std::optional<core::NoticeCorner::Shown> shown;
    for (int i = 0; i < 100; ++i) shown = corner.Follow(Eyes(), now += 11, true, 1, box, band.height);
    Check(shown && shown->light == 1, "it is there while the game has it up");
    Check(std::abs(LeftOf(shown->plane.pose) - core::NoticeCorner::kLeft) < 2 &&
              std::abs(AboveOf(shown->plane.pose) - core::NoticeCorner::kAbove) < 2, "up at the left");
    const float wide = std::atan(shown->plane.width / 2 / core::SubtitlePlace::kDistance) * 2 * kDegrees;
    Check(wide > 12 && wide < 20, "small");
    Check(std::abs(shown->plane.width / shown->plane.height - 512.f / 187) < .01f, "and in its own proportions");
    const auto faces = core::Rotate(shown->plane.pose.orientation, {0, 0, 1});
    const auto to_head = core::Vec3{0, 1.7f, 0} - shown->plane.pose.position;
    Check((faces.x * to_head.x + faces.y * to_head.y + faces.z * to_head.z) / core::Length(to_head) > .99f, "it faces him");

    const auto edge = [&](const core::NoticeCorner::Shown& it) {
        return it.plane.pose.position + core::Rotate(it.plane.pose.orientation, {-it.plane.width / 2, 0, 0});
    };
    const auto before = edge(*shown);
    auto longer = box;
    longer.width += 300;
    shown = corner.Follow(Eyes(), now += 11, true, 2, longer, band.height);
    Check(core::Length(edge(*shown) - before) < .001f, "a longer one begins where the one before did");

    shown = corner.Follow(Eyes(5 / kDegrees), now += 11, true, 2, longer, band.height);
    Check(core::Length(edge(*shown) - before) < .01f, "a glance finds it where it was");
    for (int i = 0; i < 400; ++i) shown = corner.Follow(Eyes(1), now += 11, true, 2, longer, band.height);
    const float left = LeftOf({shown->plane.pose.orientation, edge(*shown)}) - kDegrees;
    Check(std::abs(left - LeftOf({{}, before})) < 3, "a turn takes it along");
}

// The copies stop when the panel goes, so the first look at the next notice still has the one before in it.
void Old() {
    const auto band = core::NoticeRect(2560, 1440);
    const core::PixelRect box{102, 60, 512, 187};
    core::NoticeCorner corner;
    std::uint64_t now = 1000;
    for (int i = 0; i < 50; ++i) corner.Follow(Eyes(), now += 11, true, 7, box, band.height);
    std::optional<core::NoticeCorner::Shown> shown = corner.Follow(Eyes(), now += 11, false, 7, box, band.height);
    Check(shown && shown->light < 1, "it fades");
    for (int i = 0; i < 50; ++i) shown = corner.Follow(Eyes(), now += 11, false, 8, box, band.height);
    Check(!shown, "and goes");
    for (int i = 0; i < 10; ++i) shown = corner.Follow(Eyes(), now += 11, true, 8, box, band.height);
    Check(!shown, "the copy of an old notice is not shown for a new one");
    shown = corner.Follow(Eyes(), now += 11, true, 9, box, band.height);
    Check(shown.has_value(), "its own copy is");
}

void Words() {
    core::SensorWords words;
    Check(!words.Follow({}, 100) && !words.Follow(4, 200), "the scans from before are none");
    Check(!words.Follow(4, 300), "nor is the same count");
    Check(words.Follow(5, 400) && words.Follow({}, 500) && words.Follow(5, 400 + core::SensorWords::kLastsMs - 1), "a scan shows the words for a while");
    Check(!words.Follow(5, 400 + core::SensorWords::kLastsMs), "and then they go");
    Check(words.Follow(6, 20000) && words.Follow(7, 25000) && words.Follow(7, 32000), "a second one begins the time anew");
    Check(!words.Follow(1, 40000) && !words.Follow(1, 40100) && words.Follow(2, 40200), "a new world counts from one, and that is no scan");
}

}  // namespace

int main() {
    Band();
    Place();
    Old();
    Words();
    return 0;
}
