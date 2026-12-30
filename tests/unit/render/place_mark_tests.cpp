// The picture of the placement mark: legible over any ground, by day and by night.
#include "core/preview_mark.h"
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "place mark: %s\n", why);
    std::exit(1);
}

float Light(ImU32 colour) {
    const auto linear = [](unsigned byte) {
        const float v = byte / 255.f;
        return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
    };
    return .2126f * linear(colour & 255) + .7152f * linear(colour >> 8 & 255) + .0722f * linear(colour >> 16 & 255);
}
float Contrast(float a, float b) { return (std::max(a, b) + .05f) / (std::min(a, b) + .05f); }

struct Box { float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f; };

}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    std::uint64_t pictures[2]{};
    std::set<ImU32> inks[2];
    for (const bool refused : {false, true}) {
        ui.PlaceMark(refused);
        pictures[refused] = ui.picture();
        Box dark, bright;
        float darkest = 1, brightest = 0;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                Check(v.pos.x >= 0 && v.pos.x <= render::kMarkWidth && v.pos.y >= 0 && v.pos.y <= render::kMarkHeight, "it fits its picture");
                if (v.col >> 24 != 255) continue;  // the soft edge of a line
                inks[refused].insert(v.col);
                const float light = Light(v.col);
                auto& box = light < .01f ? dark : bright;
                box.left = std::min(box.left, v.pos.x), box.right = std::max(box.right, v.pos.x);
                box.top = std::min(box.top, v.pos.y), box.bottom = std::max(box.bottom, v.pos.y);
                darkest = std::min(darkest, light), brightest = std::max(brightest, light);
            }
        }
        Check(dark.left <= bright.left - 4 && dark.right >= bright.right + 4 && dark.top <= bright.top - 4 && dark.bottom >= bright.bottom + 4,
              "black runs around everything bright");
        for (int ground = 0; ground <= 100; ++ground) {  // from night to snow in the sun
            const float light = ground / 100.f;
            Check(std::max(Contrast(light, darkest), Contrast(light, brightest)) >= 3, "the ground never hides both of its colours");
        }
        const float foot = render::kMarkHeight * (1 - core::kMarkFoot);
        Check(bright.top < 60 && bright.bottom > foot + 20 && bright.bottom < foot + 60, "a post that rises from a ring around the spot");
        ui.PlaceMark(refused);
        Check(ui.picture() == pictures[refused], "a mark that stays draws nothing again");
    }
    Check(render::kMarkWidth == render::kMarkHeight * core::kMarkAspect, "the picture and its place have one shape");
    Check(pictures[0] != pictures[1] && inks[0] != inks[1], "a place that the game refuses looks different");
    ui.LadderAimDot();
    const auto dot = ui.picture();
    Check(dot != pictures[1] && ui.draw_data()->TotalVtxCount > 0, "the ladder dot replaces the anchor mark");
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer)
            Check(v.pos.x > 0 && v.pos.x < render::kAimDotSize && v.pos.y > 0 && v.pos.y < render::kAimDotSize, "dot fits its own texture");
    ui.LadderAimDot();
    Check(dot == ui.picture(), "the dot follows the head without repainting");
    for (unsigned direction = 0; direction < 24; ++direction) {
        ui.Observer(direction);
        const auto sign = ui.picture();
        Check(ui.draw_data()->TotalVtxCount > 0 && sign != dot, "the observer is a separate visible sign");
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                Check(v.pos.x > 0 && v.pos.x < render::kCountSize && v.pos.y > 0 && v.pos.y < render::kCountSize, "no cropped sector");
        ui.Observer(direction);
        Check(sign == ui.picture(), "same bearing reuses the picture");
    }
}
