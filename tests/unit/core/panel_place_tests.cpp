// Where the panel stands before the player, and where a hand points on it.
#include "core/panel_place.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "panel place: %s\n", what);
    std::exit(1);
}

constexpr float kDegree = std::numbers::pi_v<float> / 180;
constexpr std::uint32_t kColumns = 1200, kRows = 800;  // a pixel is a millimetre of a panel 1.2 m by 0.8 m
const core::Vec3 kHead{1, 1.6f, 2};

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 1e-4f; }
bool Near(float a, float b, float within) { return std::abs(a - b) < within; }

// Turned to the left by `yaw`, then tilted up by `pitch`, then rolled about the line of sight by `roll`: all in radians.
core::EyePair Eyes(float yaw, float pitch, float roll = 0) {
    const core::Quat turn{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}, tilt{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    const core::Quat spin{0, 0, std::sin(roll / 2), std::cos(roll / 2)};
    const auto q = core::Multiply(core::Multiply(turn, tilt), spin);
    const auto half = core::Rotate(q, {0.03f, 0, 0});
    return {{q, kHead - half}, {q, kHead + half}};
}

// A hand at `from` that points at `to`.
core::Pose Aim(core::Vec3 from, core::Vec3 to) {
    const auto back = to - from, z = back * (-1 / core::Length(back));
    const auto side = core::Cross({0, 1, 0}, z), x = side * (1 / core::Length(side));
    return {core::FromAxes(x, core::Cross(z, x), z), from};
}

// Faces +Z at the height of a hand, two metres in front of the origin.
const core::PanelPlane kWall{{core::Quat{}, {0, 1.5f, -2}}, 1.2f, 0.8f};
const core::Vec3 kHand{0, 1.5f, 0};

void Standing() {
    const auto panel = core::PanelBefore(Eyes(0, 0), 2, 15, 1.2f, 0.8f);
    Check(panel.width == 1.2f && panel.height == 0.8f, "it has the size it was given");
    Check(Near(panel.pose.position, {1, 1.6f - 2 * std::sin(15 * kDegree), 2 - 2 * std::cos(15 * kDegree)}), "ahead of the head, below the eyes, `distance` away");

    struct Look {
        float yaw, pitch, roll;  // degrees
    };
    // Rolled heads stay below 75 degrees of pitch: closer to the vertical the head's top says where it faces, and a roll turns it.
    for (const auto& look : {Look{0, 0, 0}, {90, 0, 0}, {-135, 0, 0}, {30, 45, 0}, {30, -60, 0}, {0, -15, 10}, {0, -45, 20}, {-135, 40, -25},
                             {30, 70, 15}, {-50, -70, -30}, {10, -90, 0}, {10, 90, 0}, {200, -89, 0}, {75, 89, 0}}) {
        const auto place = core::PanelBefore(Eyes(look.yaw * kDegree, look.pitch * kDegree, look.roll * kDegree), 1.75f, 20, 1, 1);
        const auto toward = kHead - place.pose.position;
        Check(Near(core::Length(toward), 1.75f, 1e-4f), "always at the distance");
        Check(Near(std::asin(toward.y / core::Length(toward)), 20 * kDegree, 1e-4f), "and the angle below the eyes");
        const auto front = core::Rotate(place.pose.orientation, {0, 0, 1});
        Check(Near(front, toward * (1 / core::Length(toward))), "it shows its front to the eyes");
        Check(Near(core::Rotate(place.pose.orientation, {1, 0, 0}).y, 0, 1e-4f) && core::Rotate(place.pose.orientation, {0, 1, 0}).y > 0.9f,
              "and stands upright, leaning back only that far");
        Check(Near(place.pose.position, core::PanelBefore(Eyes(look.yaw * kDegree, 0), 1.75f, 20, 1, 1).pose.position),
              "looking up or down, or a head rolled, moves it no more than looking level");
    }
    // Straight down the top of the head points where it faces, so a roll turns the panel with it. Straight up it is the back of it.
    const float roll = 30 * kDegree;
    const auto down = core::PanelBefore(Eyes(0, -90 * kDegree, roll), 2, 0, 1, 1), up = core::PanelBefore(Eyes(0, 90 * kDegree, roll), 2, 0, 1, 1);
    Check(Near(down.pose.position, kHead + core::Vec3{-std::sin(roll), 0, -std::cos(roll)} * 2), "bent right down and rolled, it stands where the top of the head points");
    Check(Near(up.pose.position, kHead + core::Vec3{std::sin(roll), 0, -std::cos(roll)} * 2), "bent right back, where it would point if the head were upright");

    const auto left = core::PanelBefore(Eyes(90 * kDegree, 0), 2, 0, 1, 1);
    Check(Near(left.pose.position, {-1, 1.6f, 2}), "a head turned a quarter to the left has it on that side");
    const auto behind = core::PanelBefore(Eyes(180 * kDegree, 0), 2, 0, 1, 1);
    Check(Near(behind.pose.position, {1, 1.6f, 4}), "and turned right round, behind where it was");
}

void PlacementLabel() {
    const core::Pose head{{}, kHead};
    const auto target = kHead + core::Vec3{.65f, -.7f, -3};
    const auto label = core::LabelAbovePreview(head, target, 4);
    Check(label && label->pose.position.x == target.x && label->pose.position.z == target.z &&
          label->pose.position.y > target.y && label->pose.position.y < head.position.y,
          "a construction label sits above the actual preview without moving it to the centre of the gaze");
    const auto toward = head.position - label->pose.position;
    Check(Near(core::Rotate(label->pose.orientation, {0, 0, 1}), toward * (1 / core::Length(toward))),
          "a construction label faces the player without rolling with the controller");
    Check(!core::LabelAbovePreview(head, kHead + core::Vec3{0, 0, 3}, 4) &&
          !core::LabelAbovePreview(head, kHead, 4), "no construction label for a target behind the player or at the eyes");
}

void Counting() {
    const core::Pose head{core::Quat{0, std::sin(.4f), 0, std::cos(.4f)}, kHead};
    const auto plane = core::CountBelow(head);
    const auto way = plane.pose.position - head.position;
    const auto ahead = core::Rotate(head.orientation, {0, 0, -1}), side = core::Rotate(head.orientation, {1, 0, 0});
    const float below = std::atan2(-way.y, core::Dot(way, ahead)) * 57.2958f;
    Check(std::abs(core::Dot(way, side)) < 1e-4f && below > 10 && below < 20, "the count is straight below the middle of the view, and in it");
    Check(Near(core::Rotate(plane.pose.orientation, {0, 0, 1}), way * (-1 / core::Length(way))), "and faces the eyes");
}

void Pointing() {
    auto hit = core::PointOn(kWall, core::Pose{core::Quat{}, kHand}, kColumns, kRows);
    Check(hit && Near(hit->x, 600, 0.05f) && Near(hit->y, 400, 0.05f) && Near(hit->distance, 2, 1e-4f), "straight at the middle of it");
    hit = core::PointOn(kWall, core::Pose{core::Quat{}, {0.3f, 1.7f, 0}}, kColumns, kRows);
    Check(hit && Near(hit->x, 900, 0.05f) && Near(hit->y, 200, 0.05f), "to the right and up, the pixels go right and up the picture");
    hit = core::PointOn(kWall, Aim({0, 0, 1}, {0, 1.5f, -2}), kColumns, kRows);
    Check(hit && Near(hit->x, 600, 0.05f) && Near(hit->y, 400, 0.05f) && Near(hit->distance, std::sqrt(11.25f), 1e-3f),
          "from a place that is off the line, the distance is that of the ray");

    // The corners, from half a pixel inside and half a pixel outside.
    for (const auto& [x, y] : {std::pair{0.0f, 0.0f}, {1200.0f, 0.0f}, {0.0f, 800.0f}, {1200.0f, 800.0f}}) {
        const float inx = x == 0 ? 0.5f : x - 0.5f, iny = y == 0 ? 0.5f : y - 0.5f, outx = x == 0 ? -0.5f : x + 0.5f, outy = y == 0 ? -0.5f : y + 0.5f;
        const auto in = core::PointOn(kWall, Aim(kHand, core::PlaceOn(kWall, inx, iny, kColumns, kRows)), kColumns, kRows);
        Check(in && Near(in->x, inx, 0.05f) && Near(in->y, iny, 0.05f), "a corner is on the panel, where it says");
        Check(!core::PointOn(kWall, Aim(kHand, core::PlaceOn(kWall, outx, outy, kColumns, kRows)), kColumns, kRows), "and half a pixel past it is not");
        Check(!core::PointOn(kWall, Aim(kHand, core::PlaceOn(kWall, outx, iny, kColumns, kRows)), kColumns, kRows) &&
                  !core::PointOn(kWall, Aim(kHand, core::PlaceOn(kWall, inx, outy, kColumns, kRows)), kColumns, kRows),
              "nor past one edge");
    }
    Check(!core::PointOn(kWall, Aim(kHand, {2, 1.5f, -2}), kColumns, kRows) && !core::PointOn(kWall, Aim(kHand, {0, 3, -2}), kColumns, kRows) &&
              !core::PointOn(kWall, Aim(kHand, {0, 0.2f, -2}), kColumns, kRows),
          "beside it, above it and below it are misses");
}

void Missing() {
    Check(!core::PointOn(kWall, Aim({0, 1.5f, -4}, {0, 1.5f, 0}), kColumns, kRows), "a ray that comes from behind meets the back, and is none");
    Check(!core::PointOn(kWall, Aim({0, 1.5f, -4}, {0, 1.5f, -6}), kColumns, kRows), "also from behind and going away");
    Check(!core::PointOn(kWall, Aim(kHand, {0, 1.5f, 2}), kColumns, kRows), "a hand that points away from it is none, though the line would meet it");
    Check(!core::PointOn(kWall, Aim(kHand, {5, 1.5f, 0}), kColumns, kRows), "and one that points along it never meets it");

    const core::PanelPlane far{{core::Quat{}, {0, 1.5f, -6}}, 1.2f, 0.8f};
    Check(!core::PointOn(far, core::Pose{core::Quat{}, kHand}, kColumns, kRows), "six metres off is out of reach");
    const core::PanelPlane near{{core::Quat{}, {0, 1.5f, -4.9f}}, 1.2f, 0.8f};
    const auto hit = core::PointOn(near, core::Pose{core::Quat{}, kHand}, kColumns, kRows);
    Check(hit && Near(hit->distance, 4.9f, 1e-4f), "4.9 m is not");
    Check(!core::PointOn({{core::Quat{}, {0, 1.5f, -5.1f}}, 1.2f, 0.8f}, core::Pose{core::Quat{}, kHand}, kColumns, kRows), "5.1 m is");

    constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
    Check(!core::PointOn(kWall, core::Pose{core::Quat{}, {kNaN, 1.5f, 0}}, kColumns, kRows) &&
              !core::PointOn(kWall, core::Pose{core::Quat{kNaN, 0, 0, 1}, kHand}, kColumns, kRows),
          "a hand that is not a number points at nothing");
    Check(!core::PointOn({{core::Quat{}, {0, 1.5f, -2}}, 0, 0.8f}, core::Pose{core::Quat{}, kHand}, kColumns, kRows) &&
              !core::PointOn({{core::Quat{}, {0, 1.5f, -2}}, 1.2f, 0}, core::Pose{core::Quat{}, kHand}, kColumns, kRows),
          "and a panel with no size is never hit");
}

void Both() {
    // The panel stands where the head turns, and a hand at the eyes pointing at its middle finds the middle.
    for (const auto& [yaw, pitch] : {std::pair{0.0f, 0.0f}, {90.0f, 0.0f}, {-135.0f, 10.0f}, {200.0f, -40.0f}}) {
        const auto panel = core::PanelBefore(Eyes(yaw * kDegree, pitch * kDegree), 2, 15, 1.2f, 0.8f);
        const auto middle = core::PointOn(panel, Aim(kHead, panel.pose.position), kColumns, kRows);
        Check(middle && Near(middle->x, 600, 0.05f) && Near(middle->y, 400, 0.05f) && Near(middle->distance, 2, 1e-3f), "from the eyes, the middle of it is straight ahead of the gaze to it");
        Check(!core::PointOn(panel, Aim(panel.pose.position + (panel.pose.position - kHead), panel.pose.position), kColumns, kRows),
              "and from the far side of it, the same look finds the back");
        Check(Near(core::PlaceOn(panel, 600, 400, kColumns, kRows), panel.pose.position), "PlaceOn puts the middle pixel at its centre");

        // Every place of the picture goes there and comes back, from hands in different places.
        for (const auto& [x, y] : {std::pair{0.5f, 0.5f}, {1199.5f, 0.5f}, {300.0f, 650.0f}, {777.0f, 123.0f}, {600.0f, 400.0f}}) {
            for (const auto& hand : {kHead, kHead + core::Vec3{0.4f, -0.5f, 0}, kHead + core::Vec3{-0.3f, -0.2f, 0.4f}}) {
                const auto at = core::PlaceOn(panel, x, y, kColumns, kRows);
                const auto point = core::PointOn(panel, Aim(hand, at), kColumns, kRows);
                Check(point && Near(point->x, x, 0.1f) && Near(point->y, y, 0.1f), "a pixel is found again where it was put");
                Check(point && Near(point->distance, core::Length(at - hand), 1e-3f), "at the length of the ray");
            }
        }
    }
}

}  // namespace

int main() {
    Standing();
    PlacementLabel();
    Counting();
    Pointing();
    Missing();
    Both();
}
