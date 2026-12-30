// The counter has a small crop inside a shared overlay image. Check the actual ImGui glyphs.
#include "core/fps_meter.h"
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FPS card: %s\n", why);
    std::exit(1);
}

void Card(core::UiLanguage language) {
    render::PanelUi ui;
    ui.SetLanguage(language);
    const auto show = [&](core::FpsReading reading, unsigned hz) {
        ui.FrameCounter(reading, hz, 512, 384);
        const auto* data = ui.draw_data();
        Check(data && data->Valid && data->DisplaySize.x == 512 && data->DisplaySize.y == 384, "the backing fits the photo slot");
        std::array<unsigned, 3> digits{}, labels{};
        unsigned header = 0;
        float end_title = 0, first_peak = 1000, end_peak = 0, first_hz = 1000;
        unsigned connector = 0;
        const bool grouped = reading.ready && !reading.external;
        constexpr float boundary = render::kFpsWidth * 2.f / 3;
        constexpr auto cyan = IM_COL32(0x5a, 0xd2, 0xf0, 255), white = IM_COL32(0xe8, 0xf0, 0xf4, 255);
        for (const auto* list : data->CmdLists) for (const auto& v : list->VtxBuffer) {
            if (v.col == IM_COL32(0x8e, 0xa4, 0xae, 255)) {
                Check(std::abs(v.pos.x - boundary) < 20 && v.pos.y > 44 && v.pos.y < 110, "of/de connects the last two counts");
                ++connector;
            }
            if (v.col != cyan && v.col != white) continue;
            Check(v.pos.x > 2 && v.pos.x < render::kFpsWidth - 2 && v.pos.y > 0 && v.pos.y < render::kFpsHeight,
                  "each glyph is inside the displayed crop");
            if (v.pos.y < 44) {
                if (v.col == cyan) end_title = std::max(end_title, v.pos.x);
                else if (v.pos.x > render::kFpsWidth - 112) first_hz = std::min(first_hz, v.pos.x);
                else {
                    ++header;
                    first_peak = std::min(first_peak, v.pos.x);
                    end_peak = std::max(end_peak, v.pos.x);
                }
                continue;
            }
            constexpr auto width = render::kFpsWidth / 3;
            const auto side = static_cast<unsigned>(v.pos.x) / width;
            Check(v.pos.x > side * width + 2 && v.pos.x < (side + 1) * width - 2, "no glyph touches a divider");
            if (v.col == white) {
                Check(!grouped || std::abs(v.pos.x - boundary) > 22, "space on both sides of the connector");
                ++digits[side];
            }
            else ++labels[side];
        }
        Check(connector == (grouped ? 8u : 0u), "only a known generated count is shown as part of submissions");
        const auto pt = language == core::UiLanguage::Portuguese;
        const unsigned peak = reading.ready ? reading.peak_ms : 0;
        const auto glyphs = !peak ? 0u : peak == 10000 ? 8u : 6u + (peak >= 1000 ? 4u : peak >= 100 ? 3u : peak >= 10 ? 2u : 1u);
        Check(header == glyphs * 4, "one short peak in the header, including the cap at 10 s+");
        Check(!peak || (first_peak > end_title + 6 && first_hz > end_peak + 6), "separate title, peak and refresh rate");
        Check(labels[0] == 4 * (pt ? 9u : 8u) && labels[1] == 4 * (pt ? 7u : 9u) && labels[2] == 4 * (pt ? 8u : 9u),
              "all three language-specific labels fit in their own column");
        return digits;
    };
    Check(show({}, 0) == std::array{8u, 8u, 8u}, "dashes during warm-up");
    const auto waiting = ui.picture();
    Check(show({30, 0, 90, true}, 90) == std::array{8u, 4u, 8u}, "a measured zero has a digit");
    const auto seen = ui.picture();
    Check(seen != waiting, "a new reading redraws the counter");
    show({30, 0, 90, true}, 90);
    Check(seen == ui.picture(), "head movement alone needs no new image");
    Check(show({120, 999, 30, true, true}, 120) == std::array{12u, 8u, 8u}, "an external generator never borrows the native count");
    Check(show({30, 80, 90, true}, 90) == std::array{8u, 8u, 8u}, "the two output counts share one row");
    Check(show({9999, 9999, 9999, true}, 144) == std::array{16u, 16u, 16u}, "large values cannot overlap");
    show({30, 80, 90, true, false, 125}, 90);
    const auto hitch = ui.picture();
    show({30, 80, 90, true, false, 28}, 90);
    Check(hitch != ui.picture(), "a change of peak alone redraws the counter");
    show({30, 80, 90, true, false, 9999}, 144);
    show({30, 0, 90, true, true, 10000}, 120);
    show({30, 0, 90, true, true, 5}, 0);
}

}  // namespace

int main() {
    Card(core::UiLanguage::English);
    Card(core::UiLanguage::Portuguese);
}
