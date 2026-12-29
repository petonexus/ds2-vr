// The picture of the light on an edge: soft on every side, and brighter as the hand comes nearer.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "edge light picture: %s\n", why);
        ++failures;
    };
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    const auto strongest = [&](float light) {
        ui.EdgeLight(light);
        unsigned most = 0;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                const unsigned alpha = v.col >> 24;
                check(v.pos.x >= 0 && v.pos.x <= render::kEdgeWidth && v.pos.y >= 0 && v.pos.y <= render::kEdgeHeight, "it fits its picture");
                const bool border = v.pos.x < 1 || v.pos.x > render::kEdgeWidth - 1 || v.pos.y < 2 || v.pos.y > render::kEdgeHeight - 2;
                check(!border || alpha == 0, "with no hard border");
                most = std::max(most, alpha);
            }
        }
        return most;
    };
    const auto faint = strongest(.3f), half = strongest(.6f), full = strongest(1);
    check(faint > 30 && half > faint + 30 && full > half + 30, "a nearer hand sees more of it");
    ui.EdgeLight(1);
    const auto picture = ui.picture();
    ui.EdgeLight(.999f);
    check(ui.picture() == picture, "a hand that rests draws nothing again");

    // Two hands: each light where its hand is, in one wider picture, as bright as it would be alone.
    const auto most = [&](float from, float to) {
        unsigned strong = 0;
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer) if (v.pos.x >= from && v.pos.x < to) strong = std::max(strong, static_cast<unsigned>(v.col >> 24));
        return strong;
    };
    const float edge = render::kEdgeWidth;
    const auto width = ui.EdgeLight(.4f, 1, 2);
    check(width == 3 * render::kEdgeWidth, "the picture grows with the way between the hands");
    check(most(0, edge) > 30 && most(2 * edge, 3 * edge) > most(0, edge) + 60 && !most(edge + 2, 2 * edge - 2), "one at each end and nothing between them");
    check(ui.EdgeLight(1, 0) == render::kEdgeWidth && ui.EdgeLight(1, 1, 9) <= render::kPanelWidth, "and never outgrows the panel");
    return failures ? 1 : 0;
}
