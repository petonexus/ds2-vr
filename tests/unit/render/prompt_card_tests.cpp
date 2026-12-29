// The short list of prompts, drawn in both languages.
#include "render/panel_ui.h"

#include <imgui.h>

#include <cstdio>
#include <string>
#include <string_view>

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "prompt card: %s\n", what.c_str());
    ++failures;
}

// Everything that was drawn lies in the part of the picture that the headset is given.
bool Inside(const render::PanelUi& ui, unsigned width, unsigned height) {
    const auto* data = ui.draw_data();
    if (!data || !data->TotalVtxCount) return false;
    for (const auto* list : data->CmdLists)
        for (const auto& v : list->VtxBuffer)
            if (v.pos.x < 0 || v.pos.y < 0 || v.pos.x > static_cast<float>(width) || v.pos.y > static_cast<float>(height)) return false;
    return true;
}

void Name(core::PromptCard& card, std::size_t row, std::string_view name) {
    card.names[row] = {};
    name.copy(card.names[row].data(), card.names[row].size() - 1);
}

}  // namespace

int main() {
    using core::PromptButton;
    Check(std::string_view(core::ControllerLetter({331, 0x118, PromptButton::Y, false, true})) == "A", "a tap of the game's Y is on the right A");
    Check(std::string_view(core::ControllerLetter({181, 9, PromptButton::Y, true, true})) == "Y", "and a hold on the left Y");

    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        core::PromptCard card;
        for (const unsigned key : {0x05u, 0x118u, 0x9Cu, 0x48u, 0x2Cu}) card.list.Add({200 + key, key, PromptButton::Y, true, true});
        ui.PromptList(card);
        const auto first = ui.picture();
        Check(Inside(ui, render::kPromptsWidth, render::PromptsHeight(5)), "five rows of the mod's own words lie in the picture");
        ui.PromptList(card);
        Check(ui.picture() == first, "the same list is not drawn again");
        card.lit = 4;
        ui.PromptList(card);
        const auto last = ui.picture();
        Check(last != first && Inside(ui, render::kPromptsWidth, render::PromptsHeight(5)), "the lit row moves, to the last one too");
        card.list.items[4].ready = false;
        ui.PromptList(card);
        Check(ui.picture() != last && Inside(ui, render::kPromptsWidth, render::PromptsHeight(5)), "one that the hand may not press says so");
        const auto own = ui.picture();
        Name(card, 0, "The game's own words, and so many of them that no row could hold");
        ui.PromptList(card);
        Check(ui.picture() != own && Inside(ui, render::kPromptsWidth, render::PromptsHeight(5)), "the game's words come first, cut where the row ends");
        core::PromptCard two;
        two.list.Add({168, 5, PromptButton::X, false, true});
        two.list.Add({331, 0x118, PromptButton::Y, false, true});
        ui.PromptList(two);
        Check(Inside(ui, render::kPromptsWidth, render::PromptsHeight(2)), "a list of two needs only its own height");
    }
    return failures != 0;
}
