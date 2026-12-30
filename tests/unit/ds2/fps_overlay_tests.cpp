// One real D3D12 backing serves the optional counter and an uncropped photo in turn.
#include "ds2/fps_overlay.h"
#include "ds2/photo_card.h"
#include "ds2/vr_photo.h"
#include "render/gpu_work.h"
#include "../render/region_bench.h"

using namespace bench;

int main() {
    Gpu gpu;
    std::string error;
    constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    constexpr auto state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr auto w = ds2::VrPhoto::kSmallWidth, h = ds2::VrPhoto::kSmallHeight;
    const auto work = render::GpuWork::Create(gpu.device.Get(), gpu.queue.Get(), error);
    Must(work != nullptr, "a queue for overlays");
    const auto image = gpu.Texture(format, w, h, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, state);
    ds2::FpsOverlay counter;
    ds2::PhotoCard photo;
    Must(!counter.tried() && !counter.active(), "no counter resources by default");
    Must(counter.Open(gpu.device.Get(), gpu.queue.Get(), format, error) && photo.Open(gpu.device.Get(), error),
         "the two pictures can share this target format");
    xr::Overlay slot{};
    core::EyePair eyes{};
    const core::Pose wrist{{}, {-.25f, -.2f, -.45f}};
    const auto place = [&](std::uint64_t now) {
        photo.Place(slot, *work, wrist, {}, now);
        const bool showing = counter.Place(slot, *work, eyes, {}, core::UiLanguage::English, 90);
        if (!showing) counter.Hide();
        Must(slot.draw && slot.Image() == std::pair{w, h}, "no change of swapchain size");
        return showing;
    };
    const auto draw = [&] {
        Must(slot.draw(image.Get()), "a GPU list for the selected picture");
        work->Wait();
        if (slot.shown) slot.shown();
        return gpu.Read(image.Get(), state);
    };
    Must(place(1) && counter.active(), "the counter starts on an empty wrist");
    const auto initial = draw();
    Must(initial[70 * w + 5] != 0 && initial.back() == 0, "only the counter crop is painted");
    counter.Observe(1, 0, true, false, false, 0);
    counter.Observe(1001, 30, true, true, false, 125'000'000);
    Must(place(1002) && counter.reading().ready && counter.reading().peak_ms == 125 && draw() != initial, "both rates and peak are ready");
    const auto first = slot.pixels;
    eyes.left.position.y = eyes.right.position.y = 1.6f;
    Must(place(1010) && slot.Next(true, first) == xr::OverlayAction::Reuse, "head movement alone reuses the released image");
    const std::vector<Pixel> pixels(w * h, Bytes(30, 125, 210, 255));
    photo.Show(pixels);
    Must(!place(1011) && slot.Next(true, first) == xr::OverlayAction::Draw && draw() == pixels, "the photo takes the whole slot");
    const auto held = slot.pixels;
    Must(!place(1011 + ds2::PhotoCard::kShowsMs - 1) && slot.Next(true, held) == xr::OverlayAction::Reuse, "the photo stays up");
    Must(place(1011 + ds2::PhotoCard::kShowsMs) && slot.Next(true, held) == xr::OverlayAction::Draw && !slot.shown,
         "after the photo there is a fresh counter and no photo callback");
    Must(draw() == initial && !counter.reading().ready && !counter.reading().peak_ms,
         "after the interruption no photo, old rate or peak remains");
}
