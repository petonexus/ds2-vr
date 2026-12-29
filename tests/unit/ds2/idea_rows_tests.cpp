// The group "New" of the VR menu: a row with Off and On for each new thing that his headset still has to judge (core/ideas.h).
#include <algorithm>
#include <atomic>
#include <map>
#include <string>
#include <utility>

#include "core/ideas.h"
#include "ds2/panel_copy.h"
#include "panel_bench.h"

namespace {
using namespace panel_test;
using core::Idea;
using core::UiLanguage;

bool OnView(Bench& bench, const std::string& name) { return bench.Ask("panel where " + name).Find("ok")->yes; }

// The first and the last that have a row.
std::pair<std::string, std::string> Ends() {
    std::string first, last;
    for (const auto& idea : core::kIdeas) {
        if (!idea.row) continue;
        if (first.empty()) first = idea.name;
        last = idea.name;
    }
    Check(!first.empty(), "one has a row, or this test and the group go");
    return {first, last};
}

// Its rows come after all others, so those keep their places. What he has judged has a number and no row.
void Turning() {
    std::map<std::string, std::atomic<double>> numbers;
    core::Ideas::Hear([&](const char* name, double starts) {
        numbers[name] = starts;
        return &numbers[name];
    });
    const auto [first, last] = Ends();
    Bench bench;
    Check(numbers["idea.items"] == 1, "the spray and the rest that he carries are in the wheel from the start: seen in the game on 26 December");
    numbers[last] = 0, numbers[first] = 1;
    bench.Frame();
    bench.OpenIt();
    bench.Click("group.4");
    for (const auto& row : core::kIdeas) {
        const auto told = bench.panel->Command("panel where " + std::string(row.name) + ".less");
        Check((told.find("has no row") == std::string::npos) == row.row, std::string(row.name) + " has a row only while his headset has to judge it");
    }
    const auto on = [&](const std::string& name) { return numbers[name] == std::ranges::find(core::kIdeas, name, [](const auto& row) { return std::string(row.name); })->on; };
    const auto others = [&, first = first] {
        std::map<std::string, double> found;
        for (const auto& [name, number] : numbers) if (name != first) found[name] = number;
        return found;
    };
    const auto were = others();
    Check(OnView(bench, first + ".less"), "the first of them is on view");
    bench.Click(first + ".less");
    Check(!on(first) && others() == were, "Off turns that one off, and no other");
    Check(bench.said.back() == "panel: " + first + ": off", "the log says so: " + bench.said.back());
    Check(OnView(bench, first + ".more"), "and he stays where he was");
    const auto lines = bench.said.size();
    bench.Click(first + ".less");
    Check(!on(first) && bench.said.size() == lines, "a side that is lit takes no click");
    bench.Click(first + ".more");
    Check(on(first), "On turns it on again");
    Check(bench.Kept(bench.folder / "fit.json").find("idea") == std::string::npos, "nothing of it is kept: the next opening starts as the table says");
    bench.Ask("panel set ui_language 1"), bench.Frames(3);
    Check(OnView(bench, first + ".more") && bench.Ask("panel").Find("language")->text == "pt-BR", "in the other language too");
    for (int i = 0; i < 100 && !OnView(bench, last + ".more"); ++i) bench.hands.input.right.stick_y = -1, bench.Frames(5);
    bench.hands.input.right.stick_y = 0, bench.Frames(30);
    bench.Click(last + ".more");
    Check(on(last), "the last of them turns on as well");
    Check(last == "own.arms" && numbers[last] == 2, "that is the walk with one eye, and On is 2 there: 1 would keep one eye for a punch too");
    bench.Click(last + ".less");
    Check(numbers[last] == 0, "and Off is 0");
    core::Ideas::Hear([](const char*, double) { return static_cast<const std::atomic<double>*>(nullptr); });
}

// Words in both languages, short enough for a row, for each that has one.
void Words() {
    for (std::size_t i = 0; i < core::kIdeas.size(); ++i)
        for (const auto language : {UiLanguage::English, UiLanguage::Portuguese}) {
            const auto words = ds2::IdeaWords(static_cast<Idea>(i), language);
            const std::string name = std::string(core::kIdeas[i].name) + ": ";
            Check(words.label.empty() != core::kIdeas[i].row && words.hint.empty() != core::kIdeas[i].row, name + "a name and a line under it, if it has a row");
            if (!core::kIdeas[i].row) continue;
            Check(words.label.size() <= 28 && words.hint.size() <= 74, name + "both short");
            Check(words.hint.back() != '.', name + "a hint is no sentence with a full stop");
        }
}

}  // namespace

int main() {
    Words();
    Turning();
    std::puts("idea rows ok");
}
