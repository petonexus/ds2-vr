// The settings of the panel in their groups, a choice between two words, and the panel unfolding when it opens.
#include "panel_ui_bench.h"

namespace {

// The settings in groups: one group on view at a time, each reached by the laser and by the stick, and every setting keeps its number.
void Groups() {
    Bench b;
    b.view.groups = {{"First", render::PanelSign::View}, {"Second", render::PanelSign::Picture}};
    for (std::size_t i = 0; i < b.view.settings.size(); ++i) b.view.settings[i].group = i < 5 ? 0 : 1;
    b.view.can_recenter = true;
    b.Settle();
    const auto fifth = b.ui.Rect("setting.4.more");
    Check(fifth && b.ui.FullyVisible("setting.4.more") && (*fifth)[2] >= 80 && (*fifth)[3] >= 70, "five settings fit without scrolling, with large buttons");
    Check(!b.ui.Rect("setting.5.more") && b.ui.Rect("group.1"), "the settings of another group are not on view, but its name is");
    Check(b.Click("group.1").empty() && b.ui.Rect("setting.5.more") && !b.ui.Rect("setting.4.more"), "a click on a group shows its settings");
    Check(Is(b.Click("setting.7.more"), Kind::More, 7), "which keep the numbers they have in the view");
    Check(Is(b.Click("recenter"), Kind::Recenter, 0), "recenter is at hand in every group");
    b.Click("tab.run");
    b.Click("tab.settings");
    Check(b.ui.Rect("setting.5.more").has_value(), "the group stays while another tab is on view");
    b.ui.Show(PanelTab::Settings);
    b.Settle();
    b.Walk(-1, 0);
    b.Walk(0, 1);
    b.Walk(0, 1);
    b.Accept();
    Check(b.ui.Rect("setting.0.more").has_value(), "the stick goes left to the groups, and A shows the one it is on");
}

// The panel opens where it was closed, though its other tabs were drawn since, as the session does before it opens.
void Reopens() {
    Bench b;
    b.view = Sample(40);
    b.view.groups = {{"First", render::PanelSign::View}, {"Second", render::PanelSign::Picture}};
    for (std::size_t i = 0; i < b.view.settings.size(); ++i) b.view.settings[i].group = i < 2 ? 0 : 1;
    const auto elsewhere = [&] {
        for (const auto tab : {PanelTab::Settings, PanelTab::Run, PanelTab::Controls}) {
            b.ui.Show(tab);
            b.Settle(2);
        }
    };
    b.Settle();
    b.Click("tab.run");
    for (int i = 0; i < 17; ++i) b.Walk(0, -1);
    const float left_at = ListScroll(b.ui);
    const auto place = b.ui.Place();
    Check(left_at > 500 && place.tab == PanelTab::Run && place.scroll == left_at, "far down the list of the run");
    elsewhere();
    Check(ListScroll(b.ui) != left_at, "other pages were drawn since");
    b.ui.Show(place);
    b.Frame();
    Check(b.ui.Place().scroll == left_at, "a panel closed at once again loses nothing");
    b.Settle(4);
    Check(b.ui.tab() == PanelTab::Run && ListScroll(b.ui) == left_at, "it opens on the same tab, at the same place of its list");
    const auto first = [&] {  // the first item that is whole on view
        for (std::size_t i = 0; i < b.view.checks.size(); ++i)
            if (b.ui.FullyVisible("check." + std::to_string(i) + ".ok")) return i;
        return b.view.checks.size();
    }();
    Check(first > 5 && Is(b.Accept(), Kind::Mark, first, 1), "and the stick goes on from the first item on view");
    b.Walk(0, -1);
    Check(Is(b.Accept(), Kind::Mark, first + 1, 1), "to the one below it");

    b.Click("tab.settings");
    b.Click("group.1");
    const auto settings = b.ui.Place();
    b.view.groups.push_back({"Third", render::PanelSign::Body});
    b.Click("group.0");
    elsewhere();
    b.ui.Show(settings);
    b.Settle();
    Check(b.ui.tab() == PanelTab::Settings && b.ui.Rect("setting.5.more") && !b.ui.Rect("setting.0.more"), "the group of the settings too");
    // What is down as it opens is still no press, and a list that has grown shorter ends where it ends.
    b.ui.Show(place);
    PanelInput down;
    down.accept = true;
    Check(b.Frame(down).empty() && b.Frame(down).empty(), "what is down as it opens is no press");
    b.view = Sample(3);
    b.ui.Show(place);
    b.Settle();
    Check(ListScroll(b.ui) == 0 && b.ui.Rect("check.0.ok"), "a list that is shorter now is on view");
}

// A choice names both of its values, and only the one that does not hold can be clicked.
void Choices() {
    Bench b;
    b.view.settings[1].off = "Off";
    b.view.settings[1].on = "On";
    b.view.settings[1].less = false;  // off now
    b.Settle();
    Check(b.Click("setting.1.less").empty() && Is(b.Click("setting.1.more"), Kind::More, 1), "off now: only On can be chosen");
    b.view.settings[1].less = true;
    b.view.settings[1].more = false;
    b.Settle();
    Check(b.Click("setting.1.more").empty() && Is(b.Click("setting.1.less"), Kind::Less, 1), "on now: only Off can be");
}

// Read-only rows must remain legible and cannot act like disabled or active buttons.
void Readings() {
    Bench b;
    b.view.settings.clear();
    for (const char* value : {"29 · 90 Hz", "Native without Framegen", "Performance", "1 view", "80 %"})
        b.view.settings.push_back({"Now", "Last handoff", value, false, false, 0, -1, {}, {}, true});
    b.Settle();
    for (std::size_t i = 0; i < b.view.settings.size(); ++i) {
        const auto name = "setting." + std::to_string(i);
        Check(b.ui.FullyVisible(name + ".value") && !b.ui.Rect(name + ".less") && !b.ui.Rect(name + ".more"),
              "a visible reading, without controls");
        Check(b.Click(name + ".value").empty(), "pointing at a reading cannot change a setting");
    }
    const auto still = b.ui.picture();
    b.Settle(5);
    Check(b.ui.picture() == still, "unchanged readings keep the same picture");
    b.view.settings.front().value = "30 · 90 Hz";
    b.Settle();
    Check(b.ui.picture() != still, "one changed value reaches the picture");
}

// Frame stats begins with the FPS switch. The stick cannot scroll past it to the readings.
void FrameStats() {
    Bench b;
    b.view.groups = {{"Frame stats", render::PanelSign::View}};
    b.view.settings = {{"Show FPS in VR", "Two lines of help\nfor the counter", "", false, true, 0, -1, "Off", "On"}};
    for (const char* value : {"36 · 72 Hz", "Native without Framegen", "Balanced", "2 views", "60 %"})
        b.view.settings.push_back({"Render scale · PICO", "Per eye · Measured L 1072 / R 1064 x 1208", value, false, false, 0, -1, {}, {}, true});
    b.Settle();
    const auto first = b.ui.Rect("setting.0.more");
    Check(first && b.ui.FullyVisible("setting.0.more") && (*first)[3] >= 70, "keep the full-sized FPS switch");
    for (std::size_t i = 1; i <= 5; ++i)
        Check(b.ui.FullyVisible("setting." + std::to_string(i) + ".value"), "frame stats must fit below the switch without scrolling");
    Check(Is(b.Click("setting.0.more"), Kind::More, 0), "the FPS switch still works");
}

// The panel unfolds when it is opened, stays inside its picture meanwhile, and is then what it always was.
void Unfolds() {
    Bench b;
    b.Settle();
    const auto whole = b.ui.picture();
    const auto reach = [&] {
        float low = 1e9f, high = -1e9f;
        for (const auto* list : b.ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer) {
                low = std::min(low, v.pos.y);
                high = std::max(high, v.pos.y);
            }
        return Point{low, high};
    };
    const auto full = reach();
    b.ui.Appear();
    b.Frame();
    const auto first = reach();
    Check(first[0] > full[0] + 100 && first[1] < full[1] - 100, "it starts as a band across its middle");
    for (int i = 0; i < 20; ++i) b.Frame();
    Check(reach() == full && b.ui.picture() != whole, "and is whole after a fifth of a second");
    const auto still = b.ui.picture();
    b.Frame();
    Check(b.ui.picture() == still, "and then needs no new picture");
}

}  // namespace

int main() {
    Groups();
    Readings();
    FrameStats();
    Reopens();
    Choices();
    Unfolds();
    std::printf(g_failures ? "panel groups: %d checks failed\n" : "panel groups: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
