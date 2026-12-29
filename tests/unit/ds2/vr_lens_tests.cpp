#include "ds2/vr_lens.h"

#include <cstdio>
#include <cstdlib>

int main() {
    const auto check = [](bool ok, const char* why) {
        if (!ok) { std::fprintf(stderr, "vr lens: %s\n", why); std::exit(1); }
    };
    check(ds2::FieldText(std::nullopt) == "null", "no lens yet");
    xr::StereoFrame frame{};
    constexpr float degree = 3.14159265f / 180;
    frame.views[0].fov = {-54 * degree, 44 * degree, 48.5f * degree, -55 * degree};
    frame.views[1].fov = {-44 * degree, 54 * degree, 48.5f * degree, -55 * degree};
    frame.views[0].pose.orientation.w = frame.views[1].pose.orientation.w = 1;
    const auto text = ds2::FieldText(ds2::LensOf(frame, 1));
    check(text == "[[-54.0, 44.0, 48.5, -55.0], [-44.0, 54.0, 48.5, -55.0]]", text.c_str());
    // Of a picture that shows more than an eye is to see, its image holds the eye's own part.
    const std::array<core::Frustum, 2> own{{{-1.5f, 1, -1, 1}, {-1, 1.5f, -1, 1}}}, both{{{-1.5f, 1.5f, -1, 1}, {-1.5f, 1.5f, -1, 1}}};
    xr::DrawnEyes drawn{ds2::Angles(both)};
    check(ds2::WindowsOf(drawn) == render::kAllOfIt, "a picture is shown whole as a rule");
    drawn.window = ds2::Angles(own);
    const auto windows = ds2::WindowsOf(drawn);
    const auto near_to = [](const std::array<float, 4>& a, const std::array<float, 4>& b) {
        for (std::size_t i = 0; i < 4; ++i) if (std::abs(a[i] - b[i]) > 1e-5f) return false;
        return true;
    };
    check(near_to(windows[0], {0, 0, 2.5f / 3, 1}) && near_to(windows[1], {.5f / 3, 0, 2.5f / 3, 1}), "the left eye's part begins at the left, the right eye's ends at the right");
}
