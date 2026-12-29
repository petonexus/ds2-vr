// The sign in the dark after a defeat: it fits its picture, opens with the breath, fades up as a whole and is drawn anew only when it changes.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "dark sign picture: %s\n", why);
        ++failures;
    };
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    struct Seen { unsigned most = 0; float left = 1e9f, right = 0; int points = 0; };
    const auto look = [&](float light, float breath, bool longer = false) {
        ui.DarkSign(light, breath, longer);
        Seen seen;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                check(v.pos.x >= 0 && v.pos.x <= render::kDarkWidth && v.pos.y >= 0 && v.pos.y <= render::kDarkHeight, "it fits its picture");
                seen.most = std::max(seen.most, v.col >> 24);
                if (v.pos.y < 250) seen.left = std::min(seen.left, v.pos.x), seen.right = std::max(seen.right, v.pos.x);
                ++seen.points;
            }
        }
        return seen;
    };
    const auto shut = look(1, 0), open = look(1, 1);
    check(open.right - open.left > shut.right - shut.left + 200, "the light opens with the breath");
    check(shut.most > 200, "the words are easy to read in either");
    check(look(0, 1).most == 0 && look(.5f, 1).most < 150, "and all of it comes up together");
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        look(1, 1, false);
        look(1, 1, true);
    }
    ui.DarkSign(1, .5f, false);
    const auto picture = ui.picture();
    ui.DarkSign(1, .501f, false);
    check(ui.picture() == picture, "a breath's hair is no new picture");
    ui.DarkSign(1, .5f, true);
    check(ui.picture() != picture, "other words are");
    return failures ? 1 : 0;
}
