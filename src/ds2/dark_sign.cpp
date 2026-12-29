#include "ds2/dark_sign.h"

#include <windows.h>

#include <atomic>
#include <optional>
#include <string>

#include "core/dark_sign.h"
#include "core/subtitles.h"
#include "decima/menu.h"
#include "ds2/ammo_panel.h"
#include "render/gpu_work.h"

namespace ds2 {
namespace {

constexpr float kAway = 1.9f, kBelow = 2;  // metres, before the screen, and degrees. The game's own notices stand at the screen's left
constexpr float kWidth = .78f;             // metres
core::DarkSign g_sign;                     // both of the session's thread
std::optional<core::DarkSign::Shown> g_shown;
std::atomic<std::uint64_t> g_frames = 0;

}  // namespace

std::array<core::Tick, 2> DarkTicks(bool on, std::uint64_t now) {
    static const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    g_shown = g_sign.Follow(on && decima::KeepsItDarkAt(image), now);
    const auto beat = g_shown ? g_shown->beat : core::Tick{};
    return {beat, beat};
}

void PlaceDarkSign(xr::Overlay& overlay, render::GpuWork& gpu, AmmoPanel& pen, bool flat, const core::EyePair& eyes,
                   core::UiLanguage language, std::uint64_t now) {
    static core::SubtitlePlace place{kAway, kBelow};
    if (!g_shown || !flat || !pen.picture()) return place.Restart();
    auto* const ui = pen.ui();
    ui->SetLanguage(language);
    ui->DarkSign(g_shown->light, g_shown->breath, g_shown->longer);
    const auto at = place.Follow(eyes, now);
    const auto& turn = at.orientation;
    overlay.image_width = render::kPanelWidth;
    overlay.image_height = render::kPanelHeight;
    overlay.width = render::kDarkWidth;
    overlay.height = render::kDarkHeight;
    overlay.plane = {{{turn.x, turn.y, turn.z, turn.w}, {at.position.x, at.position.y, at.position.z}}, kWidth, kWidth * render::kDarkHeight / render::kDarkWidth};
    overlay.pixels = {ui->picture(), {0, 0, overlay.width, overlay.height}, 1};
    overlay.draw = [&pen, &gpu](ID3D12Resource* image) {
        std::string error;
        bool recorded = false;
        const bool ran = gpu.TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = pen.picture()->Record(list, pen.ui()->draw_data(), image, error);
        }, error);
        return ran && recorded;
    };
    overlay.shown = [] { ++g_frames; };
}

std::uint64_t DarkFrames() { return g_frames; }

}  // namespace ds2
