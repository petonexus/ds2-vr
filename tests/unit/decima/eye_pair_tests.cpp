#include "decima/eye_pair.h"

#include <cstdio>
#include <limits>

namespace {
int failures = 0;
void Check(bool ok, const char* text) {
    if (ok) return;
    std::printf("FAIL: %s\n", text);
    ++failures;
}
bool Near(double a, double b) { return std::abs(a - b) < 1e-6; }
}  // namespace

int main() {
    // A player looking along -X, with the head tilted by a quarter turn. Right now points up in world space.
    const decima::ViewFrustum head{{9876.0, -3947.0, 8000.0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0},
                                    0.2f, 10000, 0.08f, -0.08f, -0.19f, 0.19f, 0};
    const core::EyePair eyes{{{}, {-0.032f, 0, 0}}, {{}, {0.032f, 0, 0}}};
    const std::array<core::Frustum, 2> fields{{{-1.2f, 0.9f, -0.97f, 1.1f}, {-0.91f, 1.19f, -0.99f, 1.05f}}};
    const auto pair = decima::BuildEyePair(head, eyes, fields);
    Check(pair && Near(pair->left.position[2], 7999.968) && Near(pair->right.position[2], 8000.032),
          "the baseline rotates with the head and retains double precision");
    Check(pair && pair->left.axis_forward == head.axis_forward && pair->right.axis_forward == head.axis_forward,
          "parallel eyes stay parallel");
    Check(pair && pair->left.near_plane == 0.05f && pair->right.near_plane == 0.05f && pair->right.far_plane == head.far_plane,
          "both eyes see the player's own arms up close, and as far as the game does");
    Check(pair && Near(pair->left.left, -0.06) && Near(pair->left.right, 0.045) &&
          Near(pair->right.left, -0.0455) && Near(pair->right.right, 0.0595) &&
          Near(pair->left.bottom, -0.0485) && Near(pair->right.top, 0.0525), "each eye has its own field, at its nearest distance");
    const auto own = decima::BuildEyePair(head, eyes, fields, true);
    Check(own && own->left.near_plane == head.near_plane && Near(own->left.left, -0.24) && Near(own->right.right, 0.238) &&
          own->left.position == pair->left.position, "or from as near as the game's view does, through the same field");
    auto canted = eyes;
    canted.right.orientation = {0, -std::sin(0.05f), 0, std::cos(0.05f)};
    const auto yaw = decima::BuildEyePair(head, canted, fields);
    Check(yaw && yaw->left.axis_forward == head.axis_forward && Near(yaw->right.axis_forward[2], std::sin(0.1)),
          "preserve each optical axis independently");
    auto invalid = fields;
    invalid[1].up = invalid[1].down;
    Check(!decima::BuildEyePair(head, eyes, invalid), "no partial pair for a collapsed field");
    invalid = fields;
    invalid[0].left = -std::numeric_limits<float>::infinity();
    Check(!decima::BuildEyePair(head, eyes, invalid), "reject infinite tangent");
    auto bad = eyes;
    bad.right = bad.left;
    Check(!decima::BuildEyePair(head, bad, fields), "reject duplicated eye");
    const auto coincident = decima::BuildEyePair(head, core::EyePair{}, fields);
    Check(coincident && coincident->left.position == head.position && coincident->right.position == head.position &&
          coincident->left.right != coincident->right.right, "zero separation keeps both positions exact and each projection independent");

    Check(!decima::BuildEyePair(head, {eyes.right, eyes.left}, fields), "reject swapped eyes");
    bad = eyes;
    bad.left.position.y = 1.65f;
    Check(!decima::BuildEyePair(head, bad, fields), "reject a pose still in room space");
    auto lens = head;
    lens.near_plane = 0;
    Check(!decima::BuildEyePair(lens, eyes, fields), "reject invalid depth range");
    lens = head;
    lens.projection_mode = 1;
    Check(!decima::BuildEyePair(lens, eyes, fields), "only the observed perspective mode is supported");
    return failures ? 1 : 0;
}
