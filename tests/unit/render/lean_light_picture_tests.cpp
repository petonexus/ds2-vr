// The light on the side that pulls: it bends to that side, fits its picture without a hard border, and grows with the lean.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "lean light picture: %s\n", why);
        ++failures;
    };
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    struct Seen { unsigned most = 0, border = 0; float top = 1e9f, bottom = 0, furthest = 0, ends = 0; };
    const auto look = [&](std::size_t side, float strength) {
        ui.LeanLight(side, strength);
        Seen seen;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                check(v.pos.x >= 0 && v.pos.x <= render::kLeanWidth && v.pos.y >= 0 && v.pos.y <= render::kLeanHeight, "it fits its picture");
                const unsigned alpha = v.col >> 24;
                seen.most = std::max(seen.most, alpha);
                const float out = side ? v.pos.x : render::kLeanWidth - v.pos.x;
                if (v.pos.y < seen.top) seen.top = v.pos.y, seen.ends = out;
                seen.bottom = std::max(seen.bottom, v.pos.y);
                if (out > seen.furthest + .5f) seen.border = 0;
                if (out > seen.furthest - .5f) seen.border = std::max(seen.border, alpha);
                seen.furthest = std::max(seen.furthest, out);
            }
        }
        return seen;
    };
    for (const std::size_t side : {0u, 1u}) {
        const auto weak = look(side, 0), strong = look(side, 1);
        check(weak.most > 80 && strong.most > weak.most + 60, "brighter near the fall, and never too faint to see");
        check(!weak.border && !strong.border, "without a hard border");
        check(strong.bottom - strong.top > weak.bottom - weak.top + 60, "and longer");
        check(strong.furthest > strong.ends + 20, "its middle bends to the side that pulls");
    }
    ui.LeanLight(1, 1);
    const auto picture = ui.picture();
    ui.LeanLight(1, .99f);
    check(ui.picture() == picture, "a lean that rests draws nothing again");
    ui.LeanLight(0, .99f);
    check(ui.picture() != picture, "and the other side is another picture");
    return failures ? 1 : 0;
}
