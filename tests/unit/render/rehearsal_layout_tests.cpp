// CPU geometry and glyph checks for the editable launcher rehearsals.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "core/json_read.h"

namespace {

using render::PanelTab;

void Check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", why);
        std::exit(1);
    }
}

struct Bench {
    render::PanelUi ui;
    render::PanelView view;

    void Settle() {
        for (int frame = 0; frame < 3; ++frame) ui.Frame({}, view);
    }

    void Walk(float x, float y) {
        render::PanelInput input;
        input.stick_x = x;
        input.stick_y = y;
        ui.Frame(input, view);
        Settle();
    }
};

void TestRehearsals(const std::filesystem::path& sources) {
    const auto read = [](const std::filesystem::path& source) {
        std::ifstream stream(source, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(stream), {}};
        std::string why;
        return core::ReadJson(text, why);
    };
    const auto clarity = read(sources / "clarity.json");
    Check(clarity.has_value(), "the proof checklist includes the clarity steps");
    std::size_t tested = 0;
    for (const auto& file : std::filesystem::directory_iterator(sources)) {
        if (file.path().extension() != ".json") continue;
        const auto recipe = read(file.path());
        Check(recipe.has_value(), "the rehearsal is readable");
        if (!recipe || !recipe->Find("ready") || !recipe->Find("ready")->yes) continue;
        ++tested;
        for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
            Bench b;
            b.ui.SetLanguage(language);
            const auto* sheet = recipe->Find(core::LanguageCode(language));
            b.view.run_title = sheet->Find("title")->text;
            b.view.checks.clear();
            for (const auto& item : sheet->Find("items")->items)
                b.view.checks.push_back({item.Find("text")->text, 0});
            if (file.path().stem() == "wrist" && clarity) {
                for (const auto& item : clarity->Find(core::LanguageCode(language))->Find("items")->items)
                    b.view.checks.push_back({item.Find("text")->text, 0});
            }
            b.ui.Show(PanelTab::Run);
            b.Settle();
            for (std::size_t i = 0; i < b.view.checks.size(); ++i) {
                const auto name = "check." + std::to_string(i);
                for (int moves = 0; moves < 40 && !b.ui.FullyVisible(name); ++moves) b.Walk(0, -1);
                const auto row = b.ui.Rect(name), pass = b.ui.Rect(name + ".ok"), fail = b.ui.Rect(name + ".not_ok");
                const bool bounds = row && pass && fail && b.ui.FullyVisible(name) && b.ui.FullyVisible(name + ".ok") &&
                    b.ui.FullyVisible(name + ".not_ok") && (*pass)[0] + (*pass)[2] < (*fail)[0];
                Check(bounds, "the translated row and both result buttons scroll fully into view without overlap");
                if (!bounds) continue;
                std::size_t glyphs = 0;
                constexpr auto white = IM_COL32(232, 240, 244, 255);
                for (const auto* list : b.ui.draw_data()->CmdLists) {
                    for (const auto& v : list->VtxBuffer) {
                        if (v.col == white && v.pos.y > (*row)[1] && v.pos.y < (*row)[1] + (*row)[3] &&
                            v.pos.x < (*pass)[0] - 2) ++glyphs;
                    }
                }
                const auto& label = b.view.checks[i].text;
                const auto letters = std::ranges::count_if(label, [](unsigned char c) {
                    return (c & 0xc0) != 0x80 && c != ' ' && c != '\n';
                });
                Check(glyphs == static_cast<std::size_t>(letters) * 4,
                      "all rehearsal text glyphs are painted inside the row and clear of the buttons");
            }
        }
    }
    Check(tested >= 7, "all shipped rehearsals in both languages were checked");
}

}  // namespace

int main(int argc, char* argv[]) {
    TestRehearsals(argc == 2 ? argv[1] : DS2VR_REHEARSALS);
}
