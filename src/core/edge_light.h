// The light on an edge that a hand could take: a soft line along it, just where the hand would close. Each hand has its own.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/panel_place.h"

namespace core {

struct EdgeGlow {
    Vec3 at, along;  // the place on the edge, and which way it runs, one long
    float light = 0;  // up to 1, more as the hand comes nearer
};

inline constexpr float kEdgeLightWidth = .48f, kEdgeLightHeight = .12f;  // metres
using EdgeGlows = std::array<std::optional<EdgeGlow>, 2>;  // left, right

// It comes up and goes down softly, and stays at its last place while it goes: the hand that shows the way is never where the
// light still is or not for a hair's breadth, and the game takes its offer back for moments while he stands at the rock.
class EdgeFade {
public:
    static constexpr float kUpMs = 120, kDownMs = 300;  // from nothing to all, and back

    void Reset() { *this = {}; }
    const EdgeGlow* seen() const { return glow_.light > 0 ? &glow_ : nullptr; }
    // Once a frame, with what the hand could take now, if anything.
    void Step(std::uint64_t now, const std::optional<EdgeGlow>& could) {
        const float passed = last_ && now >= last_ ? static_cast<float>(std::min<std::uint64_t>(now - last_, 100)) : 0;
        last_ = now;
        const float before = glow_.light, aim = could ? could->light : 0;
        if (could) glow_ = *could;
        glow_.light = aim > before ? std::min(aim, before + passed / kUpMs) : std::max(aim, before - passed / kDownMs);
    }

private:
    EdgeGlow glow_{};
    std::uint64_t last_ = 0;
};

// It lies along the edge with its middle on it and turns its front to the head about that line, so both eyes see it at the depth
// of the edge itself. None when the player looks along the edge, or from so near or far that no hand could be there.
inline std::optional<PanelPlane> LightEdge(const Pose& head, Vec3 at, Vec3 along) {
    const auto back = head.position - at;
    const float distance = Length(back), length = Length(along);
    if (!(distance >= .15f && distance <= 3.f && length > .5f)) return {};
    auto x = along * (1 / length);
    const auto across = back - x * Dot(back, x);
    const float off = Length(across);
    if (!(off >= .3f * distance)) return {};
    const auto z = across * (1 / off);
    if (Dot(x, Rotate(head.orientation, {1, 0, 0})) < 0) x = x * -1.f;
    return PanelPlane{{FromAxes(x, Cross(z, x), z), at}, kEdgeLightWidth, kEdgeLightHeight};
}

// The lights of both hands lie on one line, so one picture has them both.
struct EdgeStrip {
    PanelPlane plane;
    float left = 0, right = 0;  // how bright each is, as the player sees them: up to 1
    float apart = 0;            // metres from one to the other in the picture, in steps, so that a moving hand seldom draws it anew
};

inline std::optional<EdgeStrip> LightEdge(const Pose& head, const EdgeGlows& glows) {
    constexpr float kStep = .03f;
    const auto &a = glows[0], &b = glows[1];
    if (!a && !b) return {};
    if (!a || !b) {
        const auto& one = a ? *a : *b;
        const auto plane = LightEdge(head, one.at, one.along);
        return plane ? std::optional(EdgeStrip{*plane, one.light}) : std::nullopt;
    }
    auto plane = LightEdge(head, (a->at + b->at) * .5f, a->along);
    if (!plane) return {};
    const float way = Dot(b->at - a->at, Rotate(plane->pose.orientation, {1, 0, 0}));
    EdgeStrip strip{*plane, a->light, b->light, std::round(std::abs(way) / kStep) * kStep};
    if (way < 0) std::swap(strip.left, strip.right);  // his arms are crossed
    strip.plane.width += std::abs(way);
    return strip;
}

}  // namespace core
