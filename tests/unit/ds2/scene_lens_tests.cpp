// Both eyes of a shot on the big screen: where things land on the glass, by the lines of sight that the lens really gives.
#include "ds2/scene_lens.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "core/screen.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene lens: %s\n", why);
    std::exit(1);
}

bool Near(float a, float b, float off = 1e-4f) { return std::abs(a - b) < off; }

decima::ViewFrustum Shot(float half_width) {  // a tangent, in the shape of the game's picture
    decima::ViewFrustum camera{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .1f, 1000, 0, 0, 0, 0, 0};
    camera.left = -half_width * .1f, camera.right = half_width * .1f;
    camera.bottom = camera.left * 9 / 16, camera.top = camera.right * 9 / 16;
    return camera;
}

// Metres from the left edge of the screen at which an eye is shown a thing that far ahead of the camera, in its middle.
float OnGlass(const ds2::EyeLens& lens, const ds2::SceneView& view, int eye, float away) {
    const auto& field = lens.fields[eye];
    const float seen = (eye ? -1 : 1) * lens.separation / 2 / away;  // the tangent under which this eye sees it
    return (seen - field.left) / (field.right - field.left) * view.width;
}
// How far the right eye's picture of it lies to the right of the left eye's. More than nothing is behind the glass.
float Apart(const ds2::EyeLens& lens, const ds2::SceneView& view, float away) { return OnGlass(lens, view, 1, away) - OnGlass(lens, view, 0, away); }

}  // namespace

int main() {
    using ds2::SceneView;
    constexpr float kFar = 1e6f;
    const SceneView view{2, .064f, 4.2f};

    // A close shot: 0.8 m wide at 2 m. The eyes come closer together, and no thing lies wider apart than his own eyes are.
    const auto close = ds2::SceneLens(Shot(.2f), view);
    Check(Near(close.separation, .064f * .8f / 4.2f), "the eyes stand as much closer as the frame is smaller than the screen");
    Check(Near(Apart(close, view, 2), 0), "the subject lies in the glass");
    Check(Near(Apart(close, view, kFar), .064f), "the farthest things are straight ahead for both eyes");
    Check(Apart(close, view, 4) > .01f && Apart(close, view, 4) < .064f, "what is behind the subject lies behind the glass");
    Check(Apart(close, view, 1.5f) < -.01f, "what is before it comes out of the glass");

    // A wide one: 8 m at 2 m, more than the screen. The eyes stay as they are, and the farthest things lie closer.
    const auto wide = ds2::SceneLens(Shot(2), view);
    Check(wide.separation == .064f && Near(Apart(wide, view, 2), 0), "never wider apart than his own");
    Check(Apart(wide, view, kFar) > 0 && Apart(wide, view, kFar) < .064f, "and no eye ever turns outwards");

    // The frame of the shot: both eyes keep its width and height, and together they stand around its middle.
    for (const auto* one : {&close, &wide}) {
        const auto& lens = *one;
        for (const auto& field : lens.fields)
            Check(field.up > 0 && field.down == -field.up && field.left < 0 && field.right > 0, "a field that can be drawn");
        Check(Near(lens.fields[0].left, -lens.fields[1].right) && Near(lens.fields[0].right, -lens.fields[1].left), "the two mirror each other");
        Check(Near(lens.fields[0].right - lens.fields[0].left, lens.fields[1].right - lens.fields[1].left), "and are as wide as each other");
        Check(lens.own_near, "and nothing shows that the shot had cut away in front");
    }
    Check(Near(close.fields[0].right - close.fields[0].left, .4f) && Near(close.fields[0].up, .1125f), "as the shot has it");

    Check(ds2::SubjectOf(std::array{1.25f, 3.f}) == 1.25f, "the subject is where it begins to be sharp");
    Check(ds2::SubjectOf({}) == SceneView::kSubject && ds2::SubjectOf(std::array{.05f, 3.f}) == SceneView::kSubject &&
              ds2::SubjectOf(std::array{500.f, 900.f}) == SceneView::kSubject && ds2::SubjectOf(std::array{3.f, 1.f}) == SceneView::kSubject &&
              ds2::SubjectOf(std::array{std::numeric_limits<float>::quiet_NaN(), 3.f}) == SceneView::kSubject,
          "two metres without a focus that makes sense");

    Check(core::ScreenWidth(16 / 9.f) > 4 && core::ScreenWidth(16 / 9.f) < 4.2f && core::ScreenWidth(3) == 4.2f, "the screen is as wide as it was");

    const auto plain = ds2::ParseSceneRequest("8000", 120'000), with = ds2::ParseSceneRequest("8000 1.5", 120'000);
    Check(plain && plain->duration_ms == 8000 && plain->subject == SceneView::kSubject && with && with->subject == 1.5f, "a time, and a subject");
    const auto around = ds2::ParseSceneRequest("8000 around", 120'000), both = ds2::ParseSceneRequest("8000 around 1.5", 120'000), kept = ds2::ParseSceneRequest("kept", 120'000);
    Check(plain->way == ds2::SceneWay::Window && !plain->kept && around && around->way == ds2::SceneWay::Around && around->subject == SceneView::kSubject &&
              both && both->way == ds2::SceneWay::Around && both->subject == 1.5f && kept && kept->kept, "the way, and for as long as it is kept");
    for (const char* wrong : {"kept 1", "around", "8000 around ", "8000 aroundly", "8000 1.5 around", "", "0", "120001", "8000 ", "8000 x", "8000 0.1", "8000 21", "8000 1.5 ", "8000,1", " 8000", "-1", "8000 nan"})
        Check(!ds2::ParseSceneRequest(wrong, 120'000), wrong);
    std::puts("scene lens: all passed");
}
