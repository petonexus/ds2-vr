// The overlays against the simulator: two small pictures over the eyes' own, in the same frame, each from a swapchain
// of its own. The eyes are red and blue. The first overlay is opaque green on its left half and has no alpha on its
// right half, so the right half must show the eyes through it. The second is a small opaque magenta panel above it.
// The compositor's record says what it was given.
#include <limits>

#include "core/screen.h"
#include "harness.h"

using namespace sim;

namespace {

constexpr float kAway = 1, kHalfEyes = 0.032f, kPanelUp = 0.8f;

bool Green(Pixel pixel) { return pixel.green > 250 && pixel.red < 5 && pixel.blue < 5; }
bool Magenta(Pixel pixel) { return pixel.red > 250 && pixel.blue > 250 && pixel.green < 5; }
bool EyeColour(Pixel pixel, bool left) {
    return left ? pixel.red > 250 && pixel.green < 5 && pixel.blue < 5 : pixel.blue > 250 && pixel.green < 5 && pixel.red < 5;
}

// Where the middle of the overlays is in one eye's picture, in pixels: they lie straight ahead of the head, and each
// eye stands half its separation to one side of that.
UINT Across(const XrFovf& fov, bool left, UINT width) {
    const float from = std::tan(fov.angleLeft), to = std::tan(fov.angleRight);
    return static_cast<UINT>(((left ? kHalfEyes : -kHalfEyes) / kAway - from) / (to - from) * static_cast<float>(width));
}

// The row of the panel's middle: kPanelUp above the height of the eyes.
UINT Down(const XrFovf& fov, UINT height) {
    const float up = std::tan(fov.angleUp), down = std::tan(fov.angleDown);
    return static_cast<UINT>((up - kPanelUp / kAway) / (up - down) * static_cast<float>(height));
}

// In the middle row: green on the left of the first overlay's seam and the eye's own colour on its right. Or, when the
// overlay is not shown, the eye's colour on both sides.
void CheckSubtitles(const Picture& picture, const XrFovf& fov, bool left, bool shown, const std::string& what) {
    const UINT seam = Across(fov, left, picture.width()), row = picture.height() / 2;
    const Pixel over = picture.at(seam - 20, row), through = picture.at(seam + 20, row);
    Check(shown ? Green(over) : EyeColour(over, left), what + (shown ? ": the first overlay is over the eye" : ": the first overlay is not shown"));
    Check(EyeColour(through, left), what + ": the eye shows through where the first overlay has no alpha");
}

void CheckPanel(const Picture& picture, const XrFovf& fov, bool left, bool shown, const std::string& what) {
    const Pixel at = picture.at(Across(fov, left, picture.width()), Down(fov, picture.height()));
    Check(shown ? Magenta(at) : EyeColour(at, left), what + (shown ? ": the second overlay is over the eye" : ": the second overlay is not shown"));
}

std::size_t At(const std::string& record, const char* text, std::size_t from = 0) { return record.find(text, from); }

// What the session asked of one overlay's picture.
struct Asked {
    int times = 0;
    bool accept = true;  // what the picture answers
    bool sized = true;   // its image was always the size that was asked for, in one slice
};

void Note(Asked& asked, std::string& order, char name, ID3D12Resource* image, const xr::Overlay& overlay) {
    ++asked.times;
    order += name;
    const D3D12_RESOURCE_DESC made = image->GetDesc();
    asked.sized &= made.Width == overlay.width && made.Height == overlay.height && made.DepthOrArraySize == 1;
}

}  // namespace

int main() {
    Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    std::string error;
    const auto runtime = xr::Runtime::Open("ds2vr overlay test", error);
    if (!runtime) Fail(error);
    Gpu gpu(runtime->adapter(), runtime->feature_level());
    auto session = xr::Session::Open(*runtime, gpu.device.Get(), gpu.queue.Get(), error);
    if (!session) Fail(error);
    const auto format = static_cast<DXGI_FORMAT>(session->plan().color_format);

    std::string order;  // what happened, frame after frame: | begins one, E is the eyes drawn, A and B the overlays
    Player player(*session, [&](const xr::StereoFrame& frame) {
        gpu.FillEyes(frame.image, format, {{1, 0, 0, 1}, {0, 0, 1, 1}});
        order += 'E';
        return true;
    });
    player.each_frame = [&] { order += '|'; };
    player.ShowUntil("no frames", [&] { return player.drawn() >= 10; });
    player.Command("ipd 64\nhead pose 0 1.7 0 0 0 0");

    player.Look("plain");
    const std::string plain = player.Record("plain");
    Check(At(plain, "\"layerCount\": 1") != std::string::npos && At(plain, "\"type\": \"quad\"") == std::string::npos,
          "without overlays the frame has the eyes' picture alone");

    const core::Pose stand = core::ScreenBefore(player.eyes(), kAway);
    const xr::QuadPlane subtitles_plane{{{stand.orientation.x, stand.orientation.y, stand.orientation.z, stand.orientation.w},
                                         {stand.position.x, stand.position.y, stand.position.z}},
                                        3, 1};
    xr::QuadPlane panel_plane = subtitles_plane;
    panel_plane.pose.position.y += kPanelUp;
    panel_plane.width = 0.4f;
    panel_plane.height = 0.3f;

    Asked subtitles, panel;
    std::array<xr::Overlay, 2> overlays{xr::Overlay{subtitles_plane, 512, 128, nullptr}, xr::Overlay{panel_plane, 128, 96, nullptr}};
    overlays[0].draw = [&](ID3D12Resource* image) {
        Note(subtitles, order, 'A', image, overlays[0]);
        gpu.Fill(image, format, {0, 0, 0, 0});
        const D3D12_RECT left{0, 0, static_cast<LONG>(overlays[0].width / 2), static_cast<LONG>(overlays[0].height)};
        gpu.Fill(image, format, {0, 1, 0, 1}, &left);
        return subtitles.accept;
    };
    overlays[1].draw = [&](ID3D12Resource* image) {
        Note(panel, order, 'B', image, overlays[1]);
        gpu.Fill(image, format, {1, 0, 1, 1});
        return panel.accept;
    };
    player.overlays = overlays;

    // Both.
    const auto [left, right] = player.Look("both");
    const std::string both = player.Record("both");
    const std::size_t projection = At(both, "\"type\": \"projection\""), first = At(both, "\"type\": \"quad\""),
                      second = At(both, "\"type\": \"quad\"", first + 1);
    Check(At(both, "\"layerCount\": 3") != std::string::npos && projection != std::string::npos && first > projection &&
              second != std::string::npos,
          "the compositor got the eyes' layer and then the two overlays");
    Check(At(both, "\"sizeM\": [3.0000, 1.0000]", first) < second && At(both, "\"sizeM\": [0.4000, 0.3000]", second) != std::string::npos,
          "the overlays came in the order of the list, each the size of its plane");
    Check(At(both, "\"layerFlags\": 2,", first) < second && At(both, "\"layerFlags\": 2,", second) != std::string::npos,
          "both blend by alpha");
    Check(At(both, "\"premultiplied\": true", first) < second && At(both, "\"premultiplied\": true", second) != std::string::npos,
          "and their alpha is premultiplied");
    const auto views = player.views();
    CheckSubtitles(left, views[0].fov, true, true, "left eye");
    CheckSubtitles(right, views[1].fov, false, true, "right eye");
    CheckPanel(left, views[0].fov, true, true, "left eye");
    CheckPanel(right, views[1].fov, false, true, "right eye");
    Check(subtitles.times > 0 && panel.times > 0, "the session asked for both pictures");
    Check(subtitles.sized && panel.sized, "each image has the size that was asked for, in one slice");

    // Whatever goes wrong with one overlay costs that one, and the other and the eyes' picture are shown.
    const auto only = [&](const char* name, bool subtitles_shown, bool panel_shown, const std::string& what) {
        const auto [looked_left, looked_right] = player.Look(name);
        const std::string record = player.Record(name);
        const auto eyes = player.views();
        Check(At(record, "\"layerCount\": 2") != std::string::npos, what + ": one overlay is submitted");
        Check(At(record, subtitles_shown ? "\"sizeM\": [3.0000, 1.0000]" : "\"sizeM\": [0.4000, 0.3000]") != std::string::npos,
              what + ": and it is the " + (subtitles_shown ? "first" : "second"));
        CheckSubtitles(looked_left, eyes[0].fov, true, subtitles_shown, what + ", left eye");
        CheckSubtitles(looked_right, eyes[1].fov, false, subtitles_shown, what + ", right eye");
        CheckPanel(looked_left, eyes[0].fov, true, panel_shown, what + ", left eye");
        CheckPanel(looked_right, eyes[1].fov, false, panel_shown, what + ", right eye");
    };
    panel.accept = false;
    int before = panel.times;
    only("second_refused", true, false, "a second picture that was not drawn");
    Check(panel.times > before, "it was asked for");
    panel.accept = true;
    subtitles.accept = false;
    before = subtitles.times;
    only("first_refused", false, true, "a first picture that was not drawn");
    Check(subtitles.times > before, "it was asked for");
    subtitles.accept = true;

    overlays[1].plane.pose.position.y = std::numeric_limits<float>::quiet_NaN();
    before = panel.times;
    only("second_unplaced", true, false, "a second overlay that cannot be placed");
    Check(panel.times == before, "it was not drawn");
    overlays[1].plane.pose.position.y = panel_plane.pose.position.y;

    // A swapchain that cannot be made leaves no overlay and no trace in the frame, and the next size makes one again.
    overlays[0].width = 20000;
    before = panel.times;
    only("first_toolarge", false, true, "a first overlay too large for the runtime");
    Check(panel.times > before, "the second was still asked for");
    overlays[0].width = 512;
    player.Look("again");
    Check(At(player.Record("again"), "\"layerCount\": 3") != std::string::npos, "a size that can be made brings it back");

    // A new size for one is a new swapchain for it, and its whole image is the overlay.
    overlays[0].width = 256;
    overlays[0].height = 64;
    const auto [small_left, small_right] = player.Look("smaller");
    Check(At(player.Record("smaller"), "\"layerCount\": 3") != std::string::npos, "an overlay of another size is shown");
    CheckSubtitles(small_left, player.views()[0].fov, true, true, "smaller, left eye");
    CheckSubtitles(small_right, player.views()[1].fov, false, true, "smaller, right eye");
    CheckPanel(small_left, player.views()[0].fov, true, true, "smaller, left eye");
    CheckPanel(small_right, player.views()[1].fov, false, true, "smaller, right eye");

    Check(subtitles.sized && panel.sized, "every image had the size that was asked for");
    // The panel gets the first free allocator. The submitted composition order is verified above.
    Check(order.find("|EBA") != std::string::npos && order.find("|A") == std::string::npos && order.find("|B") == std::string::npos &&
              order.find("AE") == std::string::npos && order.find("BE") == std::string::npos && order.find("AB") == std::string::npos,
          "eyes draw first, then the top panel before the subtitles on every frame that draws both");
    Check(player.state("framesDiscarded") == 0, "no frame was lost");
    player.Leave();
    return 0;
}
