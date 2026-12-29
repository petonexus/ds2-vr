// Measures the 3D instead of looking at it: coloured panels at known distances must land where geometry says, in each
// eye, in the mod's own picture and in the one the headset would show.
#include "studio.h"

using namespace sim;

namespace {

constexpr float kNearDistance = 1, kFarDistance = 5;

lab::Box Panel(core::Vec3 position, float side, float red, float green) {
    return {{{}, position}, {side, side, 0.001f}, red, green, 0};
}

// The middle of the red or the green panel, as the tangents of the angles from straight ahead.
core::Vec3 Find(const Picture& picture, const XrFovf& fov, bool red) {
    double x = 0, y = 0, count = 0;
    for (UINT row = 0; row < picture.height(); ++row) {
        for (UINT column = 0; column < picture.width(); ++column) {
            const Pixel pixel = picture.at(column, row);
            if (red ? pixel.red > 100 && pixel.green < 60 : pixel.green > 100 && pixel.red < 60) {
                x += column + 0.5;
                y += row + 0.5;
                ++count;
            }
        }
    }
    if (count < 20) Fail(std::string(red ? "the red" : "the green") + " panel is not in the picture");
    const core::Frustum view = lab::FrustumOf(fov);
    return {view.left + static_cast<float>(x / count / picture.width()) * (view.right - view.left),
            view.up - static_cast<float>(y / count / picture.height()) * (view.up - view.down), -1};
}

// Where geometry puts it: the point turned back by the eye's own rotation. The scene is drawn with matrices; using them
// here too would let the same mistake hide on both sides.
core::Vec3 Expect(const core::Pose& eye, core::Vec3 point) {
    const core::Quat q = eye.orientation;
    const core::Vec3 seen = core::Rotate({-q.x, -q.y, -q.z, q.w}, point - eye.position);
    return {seen.x / -seen.z, seen.y / -seen.z, -1};
}

}  // namespace

int main() {
    Studio studio("ds2vr depth test");
    Player& player = studio.player();

    // Panels are placed from where the head really is, so the test does not depend on the runtime's floor.
    player.Command("ipd 64\nhead pose 0 1.7 0 0 0 0");
    const core::Vec3 head = core::HeadFromEyes(player.eyes()).position;
    const core::Vec3 near_panel = head + core::Vec3{-0.2f, 0.1f, -kNearDistance};
    const core::Vec3 far_panel = head + core::Vec3{0.6f, 0.3f, -kFarDistance};
    studio.boxes = {Panel(near_panel, 0.1f, 1, 0), Panel(far_panel, 0.5f, 0, 1)};

    // Returns how much each panel shifts between the eyes.
    const auto look = [&](const std::string& name) {
        const Pictures pictures = studio.Look(name);
        const core::EyePair eyes = player.eyes();
        core::Vec3 found[2][2];
        for (const auto* source : {&pictures.headset, &pictures.mod}) {
            const char* who = source == &pictures.mod ? "the mod's picture" : "the headset's picture";
            for (int eye = 0; eye < 2; ++eye) {
                const Picture& picture = eye == 0 ? source->first : source->second;
                for (int panel = 0; panel < 2; ++panel) {
                    const core::Vec3 at = Find(picture, player.views()[eye].fov, panel == 0);
                    const core::Vec3 expected = Expect(eye == 0 ? eyes.left : eyes.right, panel == 0 ? near_panel : far_panel);
                    const float pixel = 2.5f / picture.width();  // about one pixel of the view, in tangents
                    if (!Near(at.x, expected.x, pixel) || !Near(at.y, expected.y, pixel)) {
                        Fail(name + ": " + (panel == 0 ? "near" : "far") + " panel in " + who + ", eye " +
                             std::to_string(eye) + ", is at " + std::to_string(at.x) + "," + std::to_string(at.y) +
                             " instead of " + std::to_string(expected.x) + "," + std::to_string(expected.y));
                    }
                    found[eye][panel] = at;
                }
            }
        }
        std::printf("ok: %s: every panel is where geometry puts it, in both pictures of both eyes\n", name.c_str());
        return std::pair{found[0][0].x - found[1][0].x, found[0][1].x - found[1][1].x};
    };

    const auto [near_shift, far_shift] = look("ahead");
    std::printf("shift between the eyes: near %.4f, far %.4f\n", near_shift, far_shift);
    Check(Near(near_shift, 0.064f / kNearDistance, 0.003f), "the near panel shifts by 64 mm over 1 m");
    Check(Near(far_shift, 0.064f / kFarDistance, 0.003f), "the far panel shifts by 64 mm over 5 m");

    // Infer the moving target's position from each eye. The two captures use disjoint lanes so
    // even a variable number of submissions between captures cannot repeat a position.
    int tick = 0, lane = 0;
    studio.boxes.clear();
    studio.add = [&](const xr::ControllerFrame&, std::vector<lab::Box>& boxes) {
        const float x = 0.08f * static_cast<float>((tick++ % 4) + lane);
        boxes.push_back(Panel(head + core::Vec3{x, 0.1f, -kNearDistance}, 0.1f, 1, 0));
    };
    const auto same_instant = [](float left, float right) { return Near(left, right, 0.003f); };
    float previous_mod = 0, previous_headset = 0;
    for (int i = 0; i < 2; ++i) {
        lane = i == 0 ? -4 : 1;
        const auto moving = studio.Look("motion" + std::to_string(i));
        for (const auto* pair : {&moving.mod, &moving.headset}) {
            const auto left = Find(pair->first, player.views()[0].fov, true);
            const auto right = Find(pair->second, player.views()[1].fov, true);
            const float x0 = left.x * kNearDistance - 0.032f, x1 = right.x * kNearDistance + 0.032f;
            std::printf("%s moving target in metres: %.4f left, %.4f right\n",
                        pair == &moving.mod ? "mod" : "headset", x0, x1);
            Check(same_instant(x0, x1) && Near(left.y, right.y, 0.003f), "moving target agrees between eyes");
            float& previous = pair == &moving.mod ? previous_mod : previous_headset;
            if (i) Check(!same_instant(x0, previous), "a right eye saved at another instant is rejected");
            previous = x1;
        }
    }
    Check(tick > 1, "the target moved between submissions");
    studio.add = {};
    studio.boxes = {Panel(near_panel, 0.1f, 1, 0), Panel(far_panel, 0.5f, 0, 1)};

    player.Command("head pose 0.3 1.6 -0.2 10 -5 0");
    look("moved");
    player.Command("head pose 0 1.7 0 0 0 20");
    look("tilted");

    // A flat image must not pass for 3D: with no space between the eyes the shift has to vanish.
    player.Command("ipd 0\nhead pose 0 1.7 0 0 0 0");
    const auto [flat_near, flat_far] = look("flat");
    Check(Near(flat_near, 0, 0.003f) && Near(flat_far, 0, 0.003f), "with the eyes together nothing shifts");

    // What a hand holds is drawn where the controller is, also when the head has moved on.
    core::Vec3 held;
    studio.boxes.clear();
    studio.add = [&](const xr::ControllerFrame& controllers, std::vector<lab::Box>& boxes) {
        const xr::HandPose& grip = controllers.pose.right.grip;
        if (!grip.valid) Fail("the right controller has no pose");
        held = grip.pose.position;
        boxes.push_back({{{}, held}, {0.05f, 0.05f, 0.001f}, 1, 0, 0});
    };
    player.Command("ipd 64\nhead pose 0.1 1.6 0 5 -10 0\nhand r grip pose 0.25 1.35 -0.45 30 20 10");
    const Pictures holding = studio.Look("holding");
    for (int eye = 0; eye < 2; ++eye) {
        const core::Vec3 expected = Expect(eye == 0 ? player.eyes().left : player.eyes().right, held);
        for (const auto* source : {&holding.headset, &holding.mod}) {
            const Picture& picture = eye == 0 ? source->first : source->second;
            const core::Vec3 at = Find(picture, player.views()[eye].fov, true);
            if (!Near(at.x, expected.x, 0.003f) || !Near(at.y, expected.y, 0.003f)) Fail("the held panel is not in the hand");
        }
    }
    const core::Vec3 from_head = held - core::HeadFromEyes(player.eyes()).position;
    Check(Near(from_head.x, 0.15f) && Near(from_head.y, -0.25f) && Near(from_head.z, -0.45f),
          "the panel is in the right hand, seen by both eyes");

    studio.Leave();
    return 0;
}
