#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "cargo cards: %s\n", what.c_str());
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

core::CargoFacts Facts(std::string_view name, float kilos) {
    core::CargoFacts facts;
    name.copy(facts.name.data(), facts.name.size() - 1);
    facts.kilos = kilos;
    facts.box = std::uint8_t{100};
    facts.contents = std::uint8_t{72};
    facts.care = core::CargoCare::Fragile;
    return facts;
}

}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});

    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        auto facts = Facts("Ceramics", 12.5f);
        ui.CargoLabel(facts);
        const auto known = ui.picture();
        Check(Inside(ui, render::kCargoLabelWidth, render::kCargoLabelHeight), "the label lies in its picture");
        facts = Facts("Another name", 12.5f);
        ui.CargoLabel(facts);
        Check(ui.picture() == known, "the label names nothing, so another name draws nothing new");
        facts.kilos.reset();
        ui.CargoLabel(facts);
        Check(ui.picture() != known, "a weight that is not known is drawn as a dash");
        for (unsigned care = 0; care < core::kCargoCares; ++care) {
            facts.care = static_cast<core::CargoCare>(care);
            ui.CargoLabel(facts);
            Check(Inside(ui, render::kCargoLabelWidth, render::kCargoLabelHeight), "care " + std::to_string(care) + " fits on the label");
        }
        facts = Facts("Ladder", 5);
        ui.CargoLabel(facts);
        const auto parcel = ui.picture();
        facts.cased = false;
        ui.CargoLabel(facts);
        Check(ui.picture() != parcel && Inside(ui, render::kCargoLabelWidth, render::kCargoLabelHeight), "equipment has one line for its condition and none for a case");
        ui.CargoLabel({});
        Check(Inside(ui, render::kCargoLabelWidth, render::kCargoLabelHeight), "a label of dashes lies in its picture");

        // The line of an order: it makes the label higher, and the longest name keeps clear of the distance.
        core::CargoGoal goal;
        std::string_view("A distribution centre with a name that is much too long").copy(goal.name.data(), goal.name.size() - 1);
        goal.metres = 12'300;
        ui.CargoLabel(facts);
        const auto alone = ui.picture();
        ui.CargoLabel(facts, goal);
        const auto told = ui.picture();
        Check(told != alone && Inside(ui, render::kCargoLabelWidth, render::CargoLabelHeight(true)), "where it goes lies in the higher label");
        Check(!Inside(ui, render::kCargoLabelWidth, render::CargoLabelHeight(false)), "and under what was there before");
        ui.CargoLabel(facts, goal);
        Check(ui.picture() == told, "the same goal is not drawn again");
        goal.metres = 12'200;
        ui.CargoLabel(facts, goal);
        Check(ui.picture() != told && Inside(ui, render::kCargoLabelWidth, render::CargoLabelHeight(true)), "another distance is");
        ui.CargoLabel(facts, core::CargoGoal{});
        Check(ui.picture() != told && Inside(ui, render::kCargoLabelWidth, render::CargoLabelHeight(true)), "a place without name and distance is two dashes");
        ui.CargoLabel(facts);
        Check(ui.picture() != told && Inside(ui, render::kCargoLabelWidth, render::CargoLabelHeight(false)), "and a piece of no order has the label of before");

        core::CargoPage page;
        page.total = 9;
        page.count = core::CargoPage::kRows;
        for (unsigned i = 0; i < page.count; ++i)
            page.rows[i] = {i + 1, Facts("Metals and more metals in a case with a name that is too long", 1234.5f), i != 1};
        ui.CargoList(&page, 0, core::CargoNote::None);
        const auto first = ui.picture();
        Check(Inside(ui, render::kCargoListWidth, render::kCargoListHeight), "seven rows with long names lie in the picture");
        ui.CargoList(&page, 0, core::CargoNote::None);
        Check(ui.picture() == first, "the same list is not drawn again");
        ui.CargoList(&page, 1, core::CargoNote::None);
        const auto second = ui.picture();
        Check(second != first, "the lit row moves");
        ui.CargoList(&page, 1, core::CargoNote::NoFit);
        Check(ui.picture() != second, "a piece that does not fit says so when he closes his hand on it");
        Check(Inside(ui, render::kCargoListWidth, render::kCargoListHeight), "and that line lies in the picture");
        std::vector<std::uint64_t> notes{second, ui.picture()};
        for (const auto note : {core::CargoNote::Settled, core::CargoNote::InOrder, core::CargoNote::NotSettled}) {
            ui.CargoList(&page, 1, note);
            Check(std::ranges::find(notes, ui.picture()) == notes.end(), "what became of the load has words of its own");
            Check(Inside(ui, render::kCargoListWidth, render::kCargoListHeight), "and they lie in the picture");
            notes.push_back(ui.picture());
        }
        auto& tool = page.rows[2].facts;
        tool.cased = false;
        tool.box.reset();
        tool.contents = 91;
        ui.CargoList(&page, 0, core::CargoNote::None);
        const auto whole = ui.picture();
        tool.contents = 40;
        ui.CargoList(&page, 0, core::CargoNote::None);
        Check(ui.picture() != whole, "the row of a piece without a case shows its own wear");
        page.rows[page.count - 1] = {~std::uint64_t{0}, {}, true};
        ui.CargoList(&page, 0, core::CargoNote::None);
        const auto unnamed = ui.picture();
        page.rows[page.count - 1].settles = true;
        ui.CargoList(&page, page.count - 1, core::CargoNote::None);
        Check(ui.picture() != unnamed && Inside(ui, render::kCargoListWidth, render::kCargoListHeight), "the line that arranges the load is one of its own");
        const core::CargoPage none{};
        ui.CargoList(&none, 0, core::CargoNote::None);
        const auto empty = ui.picture();
        ui.CargoList(nullptr, 0, core::CargoNote::None);
        Check(ui.picture() != empty, "a list that the game has not answered yet is no empty one");
        page.vehicle = true;
        ui.CargoList(&page, 1, core::CargoNote::None);
        Check(ui.picture() != second, "the load of a vehicle says that it is not his own");
        Check(Inside(ui, render::kCargoListWidth, render::kCargoListHeight), "and its heading lies in the picture");
    }
    return failures != 0;
}
