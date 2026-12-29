// Measure each eye against objects in a player-anchored scene while the headset and player move independently.
#include "studio.h"

#include <array>
#include <optional>

#include "core/head_anchor.h"

using namespace sim;

namespace {

constexpr float kHalfSqrt2 = 0.70710678f;
constexpr core::Pose kAnchor{{0, kHalfSqrt2, 0, kHalfSqrt2}, {8, 2, 4}};
constexpr core::Vec3 kNear{6.75f, 2.13f, 3.79f}, kFar{3.5f, 1.72f, 4.42f};
constexpr std::array kPanels{kNear, kFar};
constexpr float kMotionStep = 0.06f;

core::Vec3 Measure(const Picture& picture, const XrFovf& fov, std::size_t panel) {
    double x = 0, y = 0, count = 0;
    for (UINT row = 0; row < picture.height(); ++row) {
        for (UINT column = 0; column < picture.width(); ++column) {
            const Pixel pixel = picture.at(column, row);
            if (panel == 0 ? pixel.red > 100 && pixel.green < 60 : pixel.green > 100 && pixel.red < 60) {
                x += column + 0.5;
                y += row + 0.5;
                ++count;
            }
        }
    }
    Check(count >= 20, panel == 0 ? "the near panel is visible" : "the far panel is visible");
    const float left = std::tan(fov.angleLeft), right = std::tan(fov.angleRight);
    const float down = std::tan(fov.angleDown), up = std::tan(fov.angleUp);
    return {left + static_cast<float>(x / count / picture.width()) * (right - left),
            up - static_cast<float>(y / count / picture.height()) * (up - down), -1};
}

// The player faces along -X, so in the neutral head's axes world -Z is right and world -X is forward.
core::Vec3 Expect(const core::Pose& eye, core::Vec3 neutral, core::Vec3 anchor, core::Vec3 panel) {
    const core::Vec3 offset = panel - anchor;
    const core::Vec3 tracking_point = neutral + core::Vec3{-offset.z, offset.y, offset.x};
    const core::Quat q = eye.orientation;
    const core::Vec3 seen = core::Rotate({-q.x, -q.y, -q.z, q.w}, tracking_point - eye.position);
    return {seen.x / -seen.z, seen.y / -seen.z, -1};
}

}  // namespace

int main() {
    Studio studio("ds2vr anchored camera test");
    Player& player = studio.player();

    player.Command("ipd 64\nhead pose 0.3 1.7 -0.45 0 0 0");
    const core::Vec3 neutral = core::HeadFromEyes(player.eyes()).position;
    core::Pose anchor = kAnchor;
    std::optional<int> motion_lane;
    unsigned tick = 0;
    studio.camera = [&](const xr::StereoFrame& frame, const xr::ControllerFrame&, std::vector<lab::Box>&) {
        core::Pose current = anchor;
        if (motion_lane) current.position.z += kMotionStep * static_cast<float>(*motion_lane + static_cast<int>(tick++ % 4));
        return core::TransformEyes(core::TrackingToWorld(current, {{}, neutral}), xr::ToEyes(frame.views));
    };
    studio.boxes = {
        {{{}, kNear}, {0.001f, 0.1f, 0.1f}, 1, 0, 0},
        {{{}, kFar}, {0.001f, 0.3f, 0.3f}, 0, 1, 0},
    };

    const auto look = [&](const std::string& name, bool neutral_head) {
        const Pictures pictures = studio.Look(name);
        const core::EyePair eyes = player.eyes();
        for (const auto* pair : {&pictures.mod, &pictures.headset}) {
            const std::string source = pair == &pictures.mod ? "mod" : "headset";
            for (std::size_t panel = 0; panel < kPanels.size(); ++panel) {
                core::Vec3 found[2];
                for (std::size_t eye = 0; eye < 2; ++eye) {
                    const Picture& picture = eye == 0 ? pair->first : pair->second;
                    found[eye] = Measure(picture, player.views()[eye].fov, panel);
                    const core::Vec3 expected = Expect(eye == 0 ? eyes.left : eyes.right, neutral, anchor.position,
                                                       kPanels[panel]);
                    const float tolerance = 3.0f / static_cast<float>(picture.width());
                    Check(Near(found[eye].x, expected.x, tolerance) && Near(found[eye].y, expected.y, tolerance),
                          name + ": " + source + " panel " + std::to_string(panel) + ", eye " + std::to_string(eye) +
                              " follows the anchored camera");
                }
                if (neutral_head) {
                    const float depth = anchor.position.x - kPanels[panel].x;
                    Check(Near(found[0].x - found[1].x, 0.064f / depth, 0.003f), name + ": " + source + " has depth");
                }
            }
        }
    };

    look("neutral", true);
    player.Command("head pose 0.51 1.51 -0.62 12 -8 17");
    look("head_moved", false);
    anchor.position = anchor.position + core::Vec3{0.18f, 0.07f, -0.12f};
    look("player_moved", false);
    player.Command("head pose 0.3 1.7 -0.45 0 0 0");
    anchor = kAnchor;
    look("returned", true);

    // The near panel is fixed. Recover the moving anchor from its location in each eye at the neutral head pose.
    const float depth = anchor.position.x - kNear.x;
    for (int lane : {-4, 1}) {
        motion_lane = lane;
        const Pictures pictures = studio.Look(lane < 0 ? "moving_left" : "moving_right");
        const auto eyes = player.eyes();
        for (const auto* pair : {&pictures.mod, &pictures.headset}) {
            const float left = Measure(pair->first, player.views()[0].fov, 0).x * depth + (eyes.left.position.x - neutral.x);
            const float right = Measure(pair->second, player.views()[1].fov, 0).x * depth + (eyes.right.position.x - neutral.x);
            const float shift = left + kNear.z - kAnchor.position.z;
            Check(Near(left, right, 0.005f), "both eyes see the player anchor at the same instant");
            const float slot = std::round(shift / kMotionStep);
            Check(slot >= static_cast<float>(lane) && slot <= static_cast<float>(lane + 3) &&
                      Near(shift, slot * kMotionStep, 0.005f),
                  "the stereo pictures belong to this set of anchor samples");
        }
    }
    Check(tick > 2, "the anchor moved across submissions");
    studio.Leave();
    return 0;
}
