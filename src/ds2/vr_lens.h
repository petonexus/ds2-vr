// Convert the two OpenXR fields of view to the game's lens and back.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <string>

#include "ds2/eyes.h"
#include "render/dense_eyes.h"
#include "xr/convert.h"
#include "xr/session.h"

namespace ds2 {

inline bool SameLens(const EyeLens& a, const EyeLens& b) {
    const auto close = [](float x, float y) { return std::abs(x - y) < 1e-4f; };
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const auto &p = a.fields[eye], &q = b.fields[eye];
        if (!close(p.left, q.left) || !close(p.right, q.right) || !close(p.up, q.up) || !close(p.down, q.down)) return false;
    }
    return close(a.separation, b.separation);
}

inline std::array<XrFovf, 2> Angles(const std::array<core::Frustum, 2>& fields) {
    std::array<XrFovf, 2> fov;
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const auto& f = fields[eye];
        fov[eye] = {std::atan(f.left), std::atan(f.right), std::atan(f.up), std::atan(f.down)};
    }
    return fov;
}
inline std::array<XrFovf, 2> Angles(const EyeLens& lens) { return Angles(lens.fields); }

// Where `seen` lies in a picture that shows `whole`, as shares of it: left, top, width, height.
inline std::array<float, 4> WindowIn(const XrFovf& whole, const XrFovf& seen) {
    const float left = std::tan(whole.angleLeft), across = std::tan(whole.angleRight) - left, top = std::tan(whole.angleUp), down = top - std::tan(whole.angleDown);
    return {(std::tan(seen.angleLeft) - left) / across, (top - std::tan(seen.angleUp)) / down, (std::tan(seen.angleRight) - std::tan(seen.angleLeft)) / across,
            (std::tan(seen.angleUp) - std::tan(seen.angleDown)) / down};
}
inline render::EyeWindows WindowsOf(const xr::DrawnEyes& drawn) {
    return {WindowIn(drawn.fov[0], drawn.Shown()[0]), WindowIn(drawn.fov[1], drawn.Shown()[1])};
}

// The field that the headset asks of each eye, for the record of a session: left, right, up and down in degrees.
inline std::string FieldText(const std::optional<EyeLens>& lens) {
    if (!lens) return "null";
    std::string text = "[";
    for (const auto& fov : Angles(*lens)) {
        constexpr float degrees = 57.29578f;
        text += std::format("{}[{:.1f}, {:.1f}, {:.1f}, {:.1f}]", text.size() > 1 ? ", " : "", fov.angleLeft * degrees,
                            fov.angleRight * degrees, fov.angleUp * degrees, fov.angleDown * degrees);
    }
    return text + "]";
}

inline EyeLens LensOf(const xr::StereoFrame& frame, double scale) {
    EyeLens lens{};
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const auto& fov = frame.views[eye].fov;
        lens.fields[eye] = core::FrustumFromAngles(fov.angleLeft, fov.angleRight, fov.angleDown, fov.angleUp);
    }
    lens.separation = core::EyeSeparation(xr::ToEyes(frame.views)) * static_cast<float>(std::clamp(scale, 0.0, 2.0));
    return lens;
}

}  // namespace ds2
