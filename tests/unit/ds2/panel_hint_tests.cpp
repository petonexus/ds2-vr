// Whether the panel shows the whole hint of each setting, in both languages, beside its buttons, has each control in Portuguese too, and
// has the letters of every page before it is opened.
#include "ds2/panel_copy.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "panel_bench.h"
#include "render/panel_ui.h"

namespace {

// The letters drawn left of `right` between `top` and `bottom`, each a quad of six indices.
int Letters(const render::PanelUi& ui, float right, float top, float bottom) {
    int count = 0;
    const ImDrawData* data = ui.draw_data();
    for (int n = 0; data && n < data->CmdLists.Size; ++n) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = 0; i + 5 < list->IdxBuffer.Size; i += 6) {
            bool inside = true;
            for (int k = 0; k < 6; ++k) {
                const auto at = list->VtxBuffer[list->IdxBuffer[i + k]].pos;
                inside = inside && at.x < right && at.y > top && at.y < bottom;
            }
            count += inside;
        }
    }
    return count;
}

int Shown(const std::string& label, const std::string& hint, const std::string& value = "Desligado", bool count_value = false) {
    render::PanelUi ui;
    render::PanelView view;
    view.groups = {{"Conforto", render::PanelSign::View}};  // beside the groups a row has the room that it has in the headset
    view.settings.push_back({label, hint, value, true, true});
    for (int i = 0; i < 3; ++i) ui.Frame({}, view);
    const auto less = ui.Rect("setting.0.less");
    if (count_value && less) {
        const auto more = ui.Rect("setting.0.more");
        if (!more) return -1;
        const float top = (*less)[1], bottom = top + (*less)[3], start = (*less)[0] + (*less)[2];
        return Letters(ui, (*more)[0] - 1, top, bottom) - Letters(ui, start + 1, top, bottom);
    }
    return less ? Letters(ui, (*less)[0] - 1, (*less)[1] - 20, (*less)[1] + 92) : -1;
}

// How many letters the graphics card has yet to be given, which is what makes a frame wait. They count as given afterwards.
int Unsent(const render::PanelUi& ui) {
    int count = 0;
    for (ImTextureData* texture : *ui.draw_data()->Textures) {
        if (texture->Status == ImTextureStatus_OK) continue;
        count += std::max(texture->Updates.Size, 1);
        texture->SetTexID(1);
        texture->SetStatus(ImTextureStatus_OK);
    }
    return count;
}

// As the session prepares the panel (vr_open.inl), then every group, every value to its ends and every tab.
void Prepared(core::UiLanguage language) {
    panel_test::Bench bench(false);
    panel_test::Write(bench.folder / "fit.json", language == core::UiLanguage::Portuguese ? R"({"version": 4, "ui_language": 1})" : R"({"version": 4})");
    bench.Start();
    auto& ui = bench.panel->ui();
    {
        ImGui::SetCurrentContext(ui.context());
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        ImGui::SetCurrentContext(nullptr);
    }
    int first = 0;
    for (const auto tab : {render::PanelTab::Settings, render::PanelTab::Run, render::PanelTab::Controls}) {
        bench.panel->Lay(tab);
        first += Unsent(ui);
    }
    panel_test::Check(first > 0, "the letters of the panel are sent before it is opened");
    bench.OpenIt();
    int late = Unsent(ui);
    bench.each = [&] { late += Unsent(ui); };
    for (int group = 0; group < 4; ++group) {
        bench.Click("group." + std::to_string(group));
        panel_test::Check(late == 0, "group " + std::to_string(group) + " of the settings needs no new letter: " + std::to_string(late));
    }
    for (const char* name : {"setting.0.less", "setting.4.more", "setting.7.more"}) bench.Click(name);
    panel_test::Check(late == 0, "nor does another value: " + std::to_string(late));
}

}  // namespace

int main() {
    Prepared(core::UiLanguage::English);
    Prepared(core::UiLanguage::Portuguese);
    int cut = 0;
    for (const auto& control : core::VrControls()) {
        if (ds2::ControlWords(control, core::UiLanguage::Portuguese).world != control.world) continue;
        std::fprintf(stderr, "no Portuguese words: %.*s\n", static_cast<int>(control.control.size()), control.control.data());
        ++cut;
    }
    const int row = Shown("", "");
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        for (int key = 0; key < static_cast<int>(core::FitKey::Count); ++key) {
            const auto words = ds2::FitWords(static_cast<core::FitKey>(key), language);
            const auto letters = [](std::string_view text) {
                return static_cast<int>(std::ranges::count_if(text, [](unsigned char c) { return c != ' ' && (c & 0xC0) != 0x80; }));
            };
            if (key == static_cast<int>(core::FitKey::LadderPlacement)) {
                core::Fit fit;
                fit.SetLanguage(language);
                for (int mode = 0; mode < 3; ++mode) {
                    fit.Set(core::FitKey::LadderPlacement, static_cast<float>(mode));
                    std::string value, hint;
                    ds2::LadderWords(fit, value, hint);
                    const auto label = std::string(words.label);
                    const int words_drawn = Shown(label, hint) - row, value_drawn = Shown(label, hint, value, true) - Shown(label, hint, "", true);
                    if (words_drawn == letters(label) + letters(hint) && value_drawn == letters(value)) continue;
                    std::fprintf(stderr, "cut ladder text (%d/%d, %d/%d): %s / %s\n", value_drawn, letters(value),
                                 words_drawn, letters(label) + letters(hint), value.c_str(), hint.c_str());
                    ++cut;
                }
            }
            const int shown = Shown(std::string(words.label), std::string(words.hint)) - row;
            if (row >= 0 && shown == letters(words.label) + letters(words.hint)) continue;
            std::fprintf(stderr, "cut to %d letters: %s / %s\n", shown, words.label.data(), words.hint.data());
            ++cut;
        }
    }
    return cut ? 1 : 0;
}
