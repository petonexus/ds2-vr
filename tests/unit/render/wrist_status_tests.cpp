// The wrist uses its existing strip for a real balance alert. No renderer or headset.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "wrist status: %s\n", what);
    std::exit(1);
}

bool Alert(const render::PanelUi& ui) {
    int vertices = 0;
    for (const auto* list : ui.draw_data()->CmdLists) {
        for (const auto& v : list->VtxBuffer) {
            if (v.col != IM_COL32(0xe8, 0x78, 0x1c, 255) || v.pos.x < 30) continue;
            Check(v.pos.y >= 0 && v.pos.y <= render::kGuideBar && v.pos.x < 440, "alert stays clear of the menu button");
            ++vertices;
        }
    }
    return vertices >= 32;
}

// The battery's line, in a truck or on a motorcycle, below the three gauges and clear of them.
void Battery(render::PanelUi& ui) {
    constexpr float kLine = 212;
    constexpr ImU32 cyan = IM_COL32(0x5a, 0xd2, 0xf0, 255), orange = IM_COL32(0xe8, 0x78, 0x1c, 255), red = IM_COL32(245, 126, 130, 255);
    const core::Vitals levels{100, 78, 60, 97, core::StaminaState::Normal};
    struct Seen {
        unsigned upper = 0, lower = 0;
        ImU32 fill = 0;
        float bar = 0, tallest = 0, first = 1000, last = 0;
    };
    const auto look = [&](core::RideGauge ride, bool unstable = false) {
        ui.WristMonitor(levels, unstable, 4, ride);
        const auto height = static_cast<float>(ride.Visible() ? render::kRideMonitorHeight : render::kMonitorHeight);
        Seen seen;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                Check(v.pos.x >= 0 && v.pos.x <= render::kMonitorWidth && v.pos.y >= 0 && v.pos.y <= height, "inside its own picture");
                ++(v.pos.y < kLine ? seen.upper : seen.lower);
                if (v.pos.y >= kLine + 43 && v.pos.y <= kLine + 57 && v.pos.x >= 58 && v.pos.x <= 248 &&
                    (v.col == cyan || v.col == orange || v.col == red)) {
                    seen.fill = v.col;
                    seen.bar = std::max(seen.bar, v.pos.x - 58);
                }
            }
            // Letters and digits come from the font atlas, four vertices each. The icon's column has none.
            for (int i = 0; i + 3 < list->VtxBuffer.Size; ++i) {
                const auto &a = list->VtxBuffer[i], &b = list->VtxBuffer[i + 1], &c = list->VtxBuffer[i + 2], &d = list->VtxBuffer[i + 3];
                if (a.pos.y < kLine || a.pos.x < 58 || !(a.pos.x < c.pos.x && a.pos.y < c.pos.y && a.uv.x < c.uv.x && a.uv.y < c.uv.y)) continue;
                if (a.pos.x != d.pos.x || b.pos.x != c.pos.x || a.pos.y != b.pos.y || c.pos.y != d.pos.y || a.uv.y != b.uv.y) continue;
                i += 3;
                seen.tallest = std::max(seen.tallest, c.pos.y - a.pos.y);
                seen.first = std::min(seen.first, a.pos.x);
                seen.last = std::max(seen.last, c.pos.x);
            }
        }
        return seen;
    };
    const auto foot = look({});
    const auto on_foot = ui.picture();
    Check(foot.tallest == 0, "no fourth line on foot");
    const auto half = look({50});
    Check(half.upper >= foot.upper && half.fill == cyan && half.bar > 94 && half.bar < 96 && half.tallest >= 28, "half a battery: half a bar, a large number");
    Check(half.last <= render::kMonitorWidth - 8, "the number keeps the column of the others");
    const auto picture = ui.picture();
    look({50});
    Check(ui.picture() == picture && picture != on_foot, "an unchanged level reuses the texture");
    Check(look({100}).bar > 189 && look({100}).first > 200, "a full battery fits its line");
    const auto over = look({120});
    Check(over.bar > 189 && over.bar < 191 && over.first > 200 && ui.picture() != picture, "past the maximum the bar stays full");
    Check(look({30}).fill == cyan && look({29}).fill == orange && look({15}).fill == orange && look({14}).fill == red, "the dashboard's own two marks");
    const auto zero = look({0, false, true});
    Check(zero.bar == 0 && zero.tallest >= 28, "an empty battery has no bar, and says 0%");
    look({10, false, true});
    const auto dead = ui.picture();
    look({10, false, false});
    Check(ui.picture() != dead, "without power looks different from low");
    const auto low = ui.picture();
    look({10, true, false});
    Check(ui.picture() != low, "charging has its bolt");
    look({50}, true);
    unsigned frame = 0;
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) frame += v.col == orange && v.pos.y > render::kRideMonitorHeight - 6;
    Check(frame, "the balance warning frames the taller monitor");
    look({});
    Check(ui.picture() == on_foot || look({}).lower == foot.lower, "leaving the vehicle takes the line away");
}

}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        Battery(ui);
    }
    using core::StaminaState;
    const core::Vitals cold{100, 78, 0, 97, StaminaState::Cold};
    ui.WristMonitor(cold, true);
    const auto monitor = ui.picture();
    unsigned blood = 0, breath = 0, warning = 0;
    for (const auto* list : ui.draw_data()->CmdLists) {
        for (const auto& vertex : list->VtxBuffer) {
            Check(vertex.pos.x >= 0 && vertex.pos.x <= render::kMonitorWidth &&
                  vertex.pos.y >= 0 && vertex.pos.y <= render::kMonitorHeight, "monitor content stays in its own picture");
            const bool track = vertex.pos.x >= 58 && vertex.pos.x <= 248;
            if (track && vertex.col == IM_COL32(245, 126, 130, 255) && vertex.pos.y >= 52 && vertex.pos.y <= 64) ++blood;
            if (track && vertex.col == IM_COL32(232, 240, 244, 255) && vertex.pos.y >= 188 && vertex.pos.y <= 200) ++breath;
            if (vertex.col == IM_COL32(232, 120, 28, 255)) ++warning;
        }
    }
    Check(monitor && blood >= 4, "the blood gauge is still drawn during a balance warning");
    Check(!breath, "zero breath has no coloured fill");
    Check(warning, "the balance warning frames the three gauges");
    ui.WristMonitor(cold, true);
    Check(ui.picture() == monitor, "the watch reuses an unchanged monitor when only its pose changes");
    auto hot = cold;
    hot.condition = StaminaState::Heat;
    ui.WristMonitor(hot, true);
    Check(ui.picture() != monitor, "the current thermal condition invalidates the wrist texture");
    const auto heat = ui.picture();
    ui.WristMonitor({}, false);
    const auto missing = ui.picture();
    Check(missing != heat, "unavailable fields have their own display");
    ui.WristMonitor({core::Vitals::kMissing, core::Vitals::kMissing, core::Vitals::kMissing,
                     core::Vitals::kMissing, StaminaState::Water}, false);
    Check(ui.picture() != missing, "the environmental warning shows without any valid gauge");
    for (int page = 0; page < 3; ++page) {
        const auto show = [&](bool warning) {
            if (page == 2) ui.ReadHud(26, true, false, false, warning);
            else ui.WristGuide(page != 0, warning);
        };
        show(false);
        const auto original = ui.picture();
        Check(original && !Alert(ui), "normal guidance has no alert");
        show(true);
        const auto changed = ui.picture();
        Check(changed && changed != original && Alert(ui), "compact, full and inspection views show an active warning");
        show(true);
        Check(ui.picture() == changed, "a sustained warning reuses the existing texture");
        show(false);
        Check(ui.picture() != changed && !Alert(ui), "the warning clears with the native flag");
        const auto plain = ui.picture();
        const auto gauges = [&](core::Vitals levels, bool warning = false) {
            if (page == 2) ui.ReadHud(26, true, false, false, warning, levels);
            else ui.WristGuide(page != 0, warning, levels);
        };
        gauges({75, 80, 0, 90});
        const auto pictured = ui.picture();
        Check(pictured != plain && !Alert(ui), "the existing watch space can show real levels, including an empty lung gauge");
        gauges({75, 80, 0, 90});
        Check(ui.picture() == pictured, "unchanged percentages reuse the same texture");
        gauges({75, 80, 1, 90});
        Check(ui.picture() != pictured, "a new reading invalidates the static watch texture");
        auto previous = ui.picture();
        for (auto state : {core::StaminaState::Cold, core::StaminaState::Heat, core::StaminaState::Water, core::StaminaState::Normal}) {
            gauges({75, 80, 1, 90, state});
            Check(ui.picture() != previous, "a different native stamina state changes the watch label");
            previous = ui.picture();
        }
        gauges({75, 80, 1, 90}, true);
        Check(Alert(ui), "the balance warning takes precedence over the gauges");
        gauges({});
        Check(!Alert(ui), "dropping a stale sample restores the ordinary menu hint");
    }
}
