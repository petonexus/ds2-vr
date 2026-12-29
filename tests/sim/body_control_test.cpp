// Drive the lab body from real OpenXR actions and read back the resulting stereo pictures.
#include "studio.h"

#include "body.h"
#include "core/head_anchor.h"
#include "room.h"

#include <algorithm>

using namespace sim;

namespace {

struct Patch {
    int pixels = 0;
    double x = 0;
    double y = 0;

    void Add(double column, double row) {
        ++pixels;
        x += column;
        y += row;
    }
    double CenterX() const { return x / pixels; }
    double CenterY() const { return y / pixels; }
};

struct View {
    Patch left_arm;
    Patch right_arm;
    Patch landmark;
};

View Measure(const Picture& picture) {
    View found;
    for (UINT row = 0; row < picture.height(); ++row) {
        for (UINT column = 0; column < picture.width(); ++column) {
            const Pixel pixel = picture.at(column, row);
            const double x = (column + 0.5) / picture.width();
            const double y = (row + 0.5) / picture.height();
            if (std::min(pixel.green, pixel.blue) > pixel.red + 65) found.left_arm.Add(x, y);
            if (std::min(pixel.red, pixel.blue) > pixel.green + 65) found.right_arm.Add(x, y);
            if (pixel.green > pixel.red + 80 && pixel.green > pixel.blue + 100) found.landmark.Add(x, y);
        }
    }
    return found;
}

std::array<View, 4> Measure(const Pictures& pictures) {
    return {Measure(pictures.headset.first), Measure(pictures.headset.second),
            Measure(pictures.mod.first), Measure(pictures.mod.second)};
}

bool Near(core::Vec3 a, core::Vec3 b, float tolerance = 0.002f) {
    return core::Length(a - b) < tolerance;
}

}  // namespace

int main() {
    Studio studio("ds2vr body test");
    Player& player = studio.player();
    lab::BodyView body;
    studio.camera = [&body](const auto& frame, const auto& controllers, auto& boxes) {
        return body.Frame(frame, controllers, boxes);
    };
    studio.boxes = lab::Room();
    studio.boxes.push_back({{{}, {0.12f, 0.45f, -1.8f}}, {0.20f, 0.32f, 0.025f}, 0.02f, 1, 0.02f});

    player.Command("ipd 64\ninput clear\nhead pose 0.12 1.70 0.18 0 -39 0\n"
                   "hand l grip pose -0.12 1.22 -0.20 0 0 0\nhand r grip pose 0.39 1.17 -0.23 0 0 0");
    const auto baseline = Measure(studio.Look("body-baseline"));
    for (const View& view : baseline) {
        Check(view.left_arm.pixels > 60 && view.right_arm.pixels > 60 && view.landmark.pixels > 60,
              "both arms and the world landmark are drawn in this eye");
    }

    constexpr core::Vec3 reach{-0.08f, 1.37f, -0.24f};
    player.Command("hand l grip pos -0.08 1.37 -0.24");
    player.ShowUntil("the left arm settles at the raised grip", [&] {
        const auto& arm = body.pose().arms[0];
        return arm && Near(arm->hand.position, reach, 0.01f);
    });
    const auto reached = Measure(studio.Look("body-left-reach"));
    for (std::size_t image = 0; image < baseline.size(); ++image) {
        Check(reached[image].left_arm.pixels > 60 && reached[image].right_arm.pixels > 60,
              "the raised and the stationary arm are still in the picture");
        Check(reached[image].left_arm.CenterY() < baseline[image].left_arm.CenterY() - 0.02 &&
              std::abs(reached[image].right_arm.CenterY() - baseline[image].right_arm.CenterY()) < 0.01,
              "raising the left grip lifts only the left arm in this eye");
    }

    player.Command("stick l 0 0.8");
    player.ShowUntil("walking advances a third of a metre", [&] { return body.pose().world_from_tracking.position.z < -0.33f; });
    player.Command("stick l 0 0");
    const core::Pose before_turn = body.pose().world_from_tracking;
    Check(Near(before_turn.position.x, 0) && Near(before_turn.position.y, 0), "left stick walks straight and level");
    const auto walked = Measure(studio.Look("body-walked"));
    for (std::size_t image = 0; image < baseline.size(); ++image) {
        Check(walked[image].landmark.pixels > baseline[image].landmark.pixels * 1.15,
              "the fixed landmark grows as the body approaches it");
        Check(walked[image].left_arm.pixels > 60 && walked[image].right_arm.pixels > 60 &&
              std::abs(walked[image].left_arm.CenterX() - reached[image].left_arm.CenterX()) < 0.02 &&
              std::abs(walked[image].right_arm.CenterX() - reached[image].right_arm.CenterX()) < 0.02,
              "walking carries both arms and eyes together");
    }

    const auto world_head = [&](const core::Pose& transform) {
        return core::TransformPose(transform, core::HeadFromEyes(player.eyes())).position;
    };
    const core::Vec3 pivot = world_head(before_turn);
    player.Command("stick r 0.9 0");
    const auto snapped = Measure(studio.Look("body-snap-right"));
    const core::Pose after_turn = body.pose().world_from_tracking;
    const core::Vec3 forward = core::Rotate(after_turn.orientation, {0, 0, -1});
    Check(Near(forward, {0.7071f, 0, -0.7071f}) && Near(world_head(after_turn), pivot),
          "holding the right stick turns once around the offset head");
    for (std::size_t image = 0; image < baseline.size(); ++image) {
        Check(snapped[image].landmark.pixels > 60 &&
              snapped[image].landmark.CenterX() < walked[image].landmark.CenterX() - 0.15,
              "the fixed landmark moves left when the body turns right");
        Check(snapped[image].left_arm.pixels > 60 && snapped[image].right_arm.pixels > 60,
              "both arms remain visible through the snap");
    }

    player.Command("stick r 0 0\nhand l valid off");
    const auto lost = Measure(studio.Look("body-left-untracked"));
    for (const View& view : lost) {
        Check(view.left_arm.pixels == 0 && view.right_arm.pixels > 60,
              "losing the left tracker hides the left arm only");
    }

    Check(player.state("framesDiscarded") == 0, "no frame was discarded");
    studio.Leave();
}
