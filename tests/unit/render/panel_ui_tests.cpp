// The panel in the headset, played with no GPU and no renderer: the laser, the trigger, A, B, the stick and the grips act on
// the layout that Dear ImGui makes, and every answer is read from what the panel says it did.
#include "render/panel_ui.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <span>
#include <string>

#include "core/control_pictures.h"
#include "core/controls.h"
#include "core/gesture_art.h"
#include "panel_ui_bench.h"
#include "render/panel_fonts.h"

namespace {

void Clicks() {
    Bench b;
    b.Settle();
    Check(b.ui.Rect("setting.2.more").has_value(), "the + of the third setting is drawn");
    Check(Is(b.Click("setting.2.more", false), Kind::More, 2), "a click on the + of the third setting gives More for 2 and nothing else");
    Check(Is(b.Click("setting.0.less"), Kind::Less, 0), "a click on the - of the first gives Less for 0");
    Check(Is(b.Click("close"), Kind::Close, 0), "the close button closes");

    b.view.settings[4].more = false;
    b.Settle();
    Check(b.ui.Rect("setting.4.more").has_value() && b.Click("setting.4.more").empty(), "a + at the end of its range is drawn and does nothing");

    PanelInput input;
    b.Frame(input);
    input.pointer = b.Centre("setting.1.less");
    input.click = true;
    b.Frame(input);
    input.pointer = b.Centre("setting.1.more");
    const auto moved = b.Frame(input);
    Check(b.ui.hovered() == "setting.1.more", "with the trigger held after pressing another button, the one under the pointer is still named");
    input.click = false;
    Check(moved.empty() && b.Frame(input).empty(), "pressing on one button and letting go on another does nothing");
    input.pointer = b.Centre("setting.2.less");
    input.click = true;
    b.Frame(input);
    input.pointer = {5, 5};
    b.Frame(input);
    input.click = false;
    Check(b.Frame(input).empty(), "pressing on a button and letting go off it does nothing");
    input.pointer = b.Centre("setting.3.more");
    input.click = true;
    Check(b.Frame(input).empty(), "the press itself does nothing: a click counts on release");
    b.Settle();
}

// Whether the line under a tab, solid cyan, is drawn.
bool Underlined(const Bench& b, std::string_view tab) {
    const auto rect = b.ui.Rect(tab);
    if (!rect) return false;
    const float half = (*rect)[2] / 2 + 1;
    return Seen(b.ui, kCyan, Point{(*rect)[0] + half - 1, (*rect)[1] + (*rect)[3] - 2}, half, false, 3) >= 4;
}

void Tabs() {
    Bench b;
    b.Settle();
    Check(b.ui.tab() == PanelTab::Settings, "it opens on the settings");
    Check(Underlined(b, "tab.settings") && !Underlined(b, "tab.run") && !Underlined(b, "tab.controls"), "the tab shown has a cyan line under it, and the others none");
    Check(b.ui.Rect("tab.settings") && b.ui.Rect("tab.run") && b.ui.Rect("tab.controls") && b.ui.Rect("close"), "the three tabs and the close button are drawn");
    Check(!b.ui.Rect("check.0.ok") && !b.ui.Rect("nothing.at.all"), "what is on another tab, or does not exist, is not shown");

    b.Click("tab.run");
    Check(b.ui.tab() == PanelTab::Run, "a click on the tab of the run shows it");
    Check(b.ui.Rect("check.0.ok") && b.ui.Rect("check.0.not_ok") && !b.ui.Rect("setting.0.less"), "the list for the run is drawn instead of the settings");
    Check(Underlined(b, "tab.run") && !Underlined(b, "tab.settings"), "and the line moves to it");
    b.Click("tab.controls");
    Check(b.ui.tab() == PanelTab::Controls && !b.ui.Rect("check.0.ok"), "and the controls");
    b.Click("tab.settings");
    Check(b.ui.tab() == PanelTab::Settings && b.ui.Rect("setting.0.less"), "and back to the settings");

    const auto step = [&](int by) {
        PanelInput input;
        input.tab_step = by;
        return b.Frame(input).empty();
    };
    bool quiet = step(1) && b.ui.tab() == PanelTab::Run;
    quiet = step(1) && b.ui.tab() == PanelTab::Controls && quiet;
    quiet = step(1) && b.ui.tab() == PanelTab::Settings && quiet;
    Check(quiet, "a grip squeezed forward goes to the next tab, and past the last to the first");
    quiet = step(-1) && b.ui.tab() == PanelTab::Controls;
    quiet = step(-1) && b.ui.tab() == PanelTab::Run && quiet;
    quiet = step(-1) && b.ui.tab() == PanelTab::Settings && quiet;
    Check(quiet, "and backward, past the first to the last");
    b.Settle();
    Check(b.ui.Rect("setting.0.less").has_value(), "what the grip showed is drawn in the same frame");

    b.ui.Show(PanelTab::Controls);
    Check(b.ui.tab() == PanelTab::Controls, "Show names the tab");
    b.Settle();
    Check(!b.ui.Rect("setting.0.less") && b.ui.Rect("tab.controls"), "and the next frame draws it");
}

// What to do, what should come of it, and the drawings over the two buttons.
void Explained() {
    Bench b;
    b.ui.Show(PanelTab::Run);
    b.Settle();
    const auto plain = *b.ui.Rect("check.0"), below = *b.ui.Rect("check.1");
    constexpr ImU32 kAmber = IM_COL32(255, 190, 60, 255);
    const auto amber = [&] {
        const auto row = *b.ui.Rect("check.0"), ok = *b.ui.Rect("check.0.ok");
        int all = 0, astray = 0;
        for (const auto* list : b.ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if ((v.col | IM_COL32_A_MASK) == kAmber) ++all, astray += v.pos.y < row[1] || v.pos.y > ok[1] || v.pos.x < ok[0] - 60 || v.pos.x > row[0] + row[2] + 1;
        return std::pair{all, astray};
    };
    Check(amber().first == 0, "a check without drawings has none");
    auto& check = b.view.checks[0];
    check.todo = "Close both grips, move the hands apart and let go of both. The trigger stays open.";
    check.result = "The preview shows, grows and is laid down.";
    b.Settle();
    const auto told = *b.ui.Rect("check.0");
    Check(told[3] > plain[3] + 60 && (*b.ui.Rect("check.1"))[1] >= below[1] + told[3] - plain[3] - 1, "the words under the text make the row taller, and the next one lower");
    check.art = {core::ReadArt("y disc 48 48 40"), core::ReadArt("w box 4 4 92 92 8; y line 9 20:48 76:48"), core::ReadArt("y poly 3 48:8 88:80 8:80; w ring 48 48 20 6; y arc 48 48 30 5 10 90")};
    b.Settle();
    const auto [all, astray] = amber();
    Check(all > 60 && astray == 0, "three drawings stand over the buttons, inside the row");
    Check(b.ui.FullyVisible("check.0.ok") && Is(b.Click("check.0.ok"), Kind::Mark, 0, 1) && Is(b.Click("check.0.not_ok"), Kind::Mark, 0, 2), "and both buttons still work");
    check.todo = check.result = "";
    b.Settle();
    Check(amber().second == 0 && (*b.ui.Rect("check.0"))[3] >= 104 + 64, "drawings without words have their room too");
}

void Marks() {
    Bench b;
    b.ui.Show(PanelTab::Run);
    b.Settle();
    Check(Is(b.Click("check.0.ok"), Kind::Mark, 0, 1), "OK on an item with no mark chooses it");
    b.view.checks[0].mark = 1;
    b.Settle();
    Check(Is(b.Click("check.0.ok"), Kind::Mark, 0, 0), "OK again clears it");
    Check(Is(b.Click("check.0.not_ok"), Kind::Mark, 0, 2), "NOT OK chooses the other one");
    b.view.checks[0].mark = 2;
    b.Settle();
    Check(Is(b.Click("check.0.ok"), Kind::Mark, 0, 1), "OK over NOT OK takes its place");
    Check(Is(b.Click("check.0.not_ok"), Kind::Mark, 0, 0), "NOT OK on a NOT OK clears it");
    Check(Is(b.Click("check.3.not_ok"), Kind::Mark, 3, 2), "the last of four is reachable");

    const auto rect = *b.ui.Rect("check.1.ok");
    const Point inside{rect[0] + rect[2] / 2, rect[1] + rect[3] / 2};
    b.view.checks[1].mark = 0;
    b.Settle();
    const int plain = Seen(b.ui, kCyan, inside, rect[2], false);
    b.view.checks[1].mark = 1;
    b.Settle();
    Check(Seen(b.ui, kCyan, inside, rect[2], false) > plain + 3, "the chosen one is lit solid");
    const auto wrong = *b.ui.Rect("check.1.not_ok");
    const Point wrong_inside{wrong[0] + wrong[2] / 2, wrong[1] + wrong[3] / 2};
    b.view.checks[1].mark = 2;
    b.Settle();
    Check(Seen(b.ui, kOrange, wrong_inside, wrong[2], false) > 3 && Seen(b.ui, kCyan, wrong_inside, wrong[2] / 2, false) == 0,
          "a chosen NOT OK is lit in the game's orange, not in cyan");

    render::PanelView none;
    b.view = none;
    b.Settle();
    Check(!b.ui.Rect("check.0.ok") && b.ui.draw_data() && b.ui.draw_data()->TotalVtxCount > 0, "with no list there is a calm line, and no buttons");
}

void Back() {
    Bench b;
    b.Settle();
    PanelInput input;
    input.back = true;
    Check(Is(b.Frame(input), Kind::Close, 0), "B closes the panel");
    Check(b.Frame(input).empty() && b.Frame(input).empty(), "held, it closes once");
    b.Frame();
    Check(Is(b.Frame(input), Kind::Close, 0), "and again for the next press");
}

void Stick() {
    Bench b;
    b.Settle();
    Check(b.Accept().empty(), "A before the focus is shown does nothing");
    Check(b.Walk(0, -1).empty(), "a stick pushed down moves the focus and does nothing else");
    Check(Is(b.Accept(), Kind::Less, 1), "A on the focused item, one down from the first, activates it");
    b.Walk(1, 0);
    Check(Is(b.Accept(), Kind::More, 1), "the stick to the right moves it to the + of the same row");
    b.Walk(0, 1);
    Check(Is(b.Accept(), Kind::More, 0), "and up to the row above");
    b.Walk(0, -0.3f);
    b.Walk(-0.3f, 0);
    Check(Is(b.Accept(), Kind::More, 0), "a stick that hardly leaves its rest moves nothing");

    PanelInput held;
    held.stick_y = -1;
    for (int i = 0; i < 27; ++i) b.Frame(held);
    b.Settle();
    Check(Is(b.Accept(), Kind::More, 1), "held for a third of a second it moves one item, not ten");
}

void Hover() {
    Bench b;
    b.Settle();
    PanelInput input;
    Check(b.ui.hovered().empty(), "with no pointer nothing is under it");
    for (const char* name : {"setting.0.less", "setting.3.more", "tab.controls", "close"}) {
        input.pointer = b.Centre(name);
        b.Frame(input);
        Check(b.ui.hovered() == name, (std::string("the pointer on ") + name + " names it").c_str());
    }
    input.pointer = Point{640, 790};
    b.Frame(input);
    Check(b.ui.hovered().empty(), "the pointer on nothing names nothing");
    input.pointer = b.Centre("tab.run");
    b.Frame(input);
    input.pointer.reset();
    b.Frame(input);
    Check(b.ui.hovered().empty(), "and with the laser gone, the name goes");
    for (const Point off : {Point{-20, 30}, Point{1290, 400}, Point{600, 812}}) {
        input.pointer = off;
        b.Frame(input);
        Check(b.ui.hovered().empty() && Seen(b.ui, kCyan, off, 40, false) == 0, "a pointer off the picture is no pointer: nothing named, no cursor");
    }

    input.pointer = b.Centre("setting.0.less");
    b.Frame(input);
    b.Walk(0, -1);
    b.Frame(input);
    Check(b.ui.hovered() == "setting.0.less", "the stick moving the focus does not take the pointer's name away");
}

void LongList() {
    Bench b;
    b.view = Sample(30);
    b.ui.Show(PanelTab::Run);
    b.Settle();
    Check(Seen(b.ui, IM_COL32(8, 14, 22, 255), {0, 0}, 2, false), "an opaque reading surface keeps world prompts out of the checklist");
    Check(b.ui.Rect("check.0.ok") && !b.ui.Rect("check.29.ok"), "the first item is in view and the last is below the edge");
    for (int i = 0; i < 29; ++i) b.Walk(0, -1);
    b.Settle();
    Check(b.ui.Rect("check.29.ok") && !b.ui.Rect("check.0.ok"), "walking down with the stick scrolls the list until the last item shows");
    Check(Is(b.Click("check.29.ok"), Kind::Mark, 29, 1), "and the last item can be marked");
    b.ui.Show(PanelTab::Run);
    b.Settle();
    Check(b.ui.Rect("check.0.ok") && !b.ui.Rect("check.29.ok"), "showing the tab again goes back to the top");
    b.Walk(0, -1);
    Check(Is(b.Accept(), Kind::Mark, 1, 1), "with the focus back on the first item, one step down is the second");
    for (int i = 0; i < 29; ++i) b.Walk(0, -1);
    b.ui.Show(PanelTab::Settings);
    b.ui.Show(PanelTab::Run);
    b.Settle();
    Check(b.ui.Rect("check.0.ok").has_value(), "so does showing another tab and this one");
}

void Controls() {
    Bench b;
    b.view = Sample(4, 30);
    b.view.controls.insert(b.view.controls.begin(), render::PanelControl{"On foot", "", ""});  // the title of a situation takes its own line
    b.ui.Show(PanelTab::Controls);
    b.Settle();
    Check(ListScroll(b.ui) == 0, "the table starts at the top");
    PanelInput input;
    input.stick_y = -1;
    for (int i = 0; i < 40; ++i) b.Frame(input);
    b.Settle(2);  // a scroll lands one frame after it is asked for
    const float down = ListScroll(b.ui);
    Check(down > 200, "a long table scrolls down with the stick, though it has nothing to focus");
    input.stick_y = 0.2f;
    for (int i = 0; i < 40; ++i) b.Frame(input);
    Check(ListScroll(b.ui) == down, "a stick at rest does not");
    input.stick_y = 1;
    for (int i = 0; i < 40; ++i) b.Frame(input);
    Check(ListScroll(b.ui) < down, "and up with the stick pushed up");
    b.ui.Show(PanelTab::Settings);  // the focus has been in the list, and the list is now a table with none
    b.Settle();
    b.Walk(0, -1);
    b.ui.Show(PanelTab::Controls);
    b.Settle();
    input.stick_y = -1;
    for (int i = 0; i < 90; ++i) b.Frame(input);
    b.Settle(2);
    Check(ListScroll(b.ui) > 740 && ListScroll(b.ui) < 830, "a stick pushed all the way scrolls it about 800 pixels in a second, and no more");
    b.ui.Show(PanelTab::Controls);
    b.Settle();
    Check(ListScroll(b.ui) == 0, "Show takes it back to the top");
}

// The input for some frames and then let go (the laser staying), every action of those frames.
std::vector<PanelAction> Hold(Bench& b, PanelInput input, int frames) {
    std::vector<PanelAction> all;
    for (int i = 0; i < frames; ++i)
        for (const auto& action : b.Frame(input)) all.push_back(action);
    input.click = input.accept = input.back = false;
    input.stick_x = input.stick_y = 0;
    for (const auto& action : b.Frame(input)) all.push_back(action);
    return all;
}

void Void() {
    Bench b;
    b.Settle();
    PanelInput pull;
    pull.click = true;
    Hold(b, pull, 4);
    b.Settle();
    b.Walk(0, -1);
    Check(Is(b.Accept(), Kind::Less, 1), "a trigger pulled with the laser off the panel is no click on the void: the stick and A still work");

    PanelInput late;
    late.click = true;
    b.Frame(late);
    late.pointer = b.Centre("setting.3.more");
    b.Frame(late);
    late.click = false;
    Check(b.Frame(late).empty() && b.Frame(late).empty(), "a pull that began off the panel is no click where the laser lets it go");
}

void Inside() {
    Bench b;
    b.Settle();
    b.Walk(1, 0);
    for (int i = 0; i < 4; ++i) b.Walk(0, 1);
    Check(Is(b.Accept(), Kind::More, 0) && b.ui.tab() == PanelTab::Settings, "the stick going up from the top row stays in the list: it does not reach the close button or the tabs");

    Bench real;  // the whole table with its drawings, as the panel of the mod has it
    for (const auto& row : core::VrControls()) {
        const bool title = row.world == core::kSituation;
        render::PanelControl control{std::string(row.control), title ? "" : std::string(row.world), ""};
        for (const auto name : core::PicturesOf(row.control)) control.art.push_back(core::ReadArt(core::ArtNamed(name)));
        real.view.controls.push_back(std::move(control));
    }
    real.ui.Show(PanelTab::Controls);
    real.Settle();
    const auto amber = [&] {
        int count = 0;
        for (const auto* list : real.ui.draw_data()->CmdLists) {
            Check(list->VtxBuffer.Size < 65536, "the drawings of the rows in view fit one list");
            for (const auto& corner : list->VtxBuffer) count += corner.col == IM_COL32(255, 190, 60, 255);
        }
        return count;
    };
    Check(amber() > 0, "the drawing of a control stands in its row");
    PanelInput down_input;
    down_input.stick_y = -1;
    for (int i = 0; i < 1200; ++i) real.Frame(down_input), amber();
    Check(amber() > 0, "down to the last one");

    for (const PanelTab tab : {PanelTab::Controls, PanelTab::Run}) {
        Bench c;
        c.view = Sample(0, 30);  // no list for the run, a long table of controls
        c.ui.Show(tab);
        c.Settle();
        for (const Point way : {Point{0, 1}, Point{0, -1}, Point{1, 0}, Point{-1, 0}}) c.Walk(way[0], way[1]);
        const auto done = c.Accept();
        Check(done.empty() && c.ui.tab() == tab, "with nothing to focus the stick and A do nothing: no tab is chosen, nothing is closed");
    }
}

void Aimed() {
    Bench b;
    b.Settle();
    PanelInput on;
    on.pointer = b.Centre("setting.2.more");
    b.Frame(on);
    Check(Is(b.Accept(on), Kind::More, 2), "with the laser on a button, A is a click on it");

    Bench c;
    c.Settle();
    c.Walk(0, -1);  // the focus on the - of the second row, its ring shown
    const Point focus = *c.Centre("setting.1.less"), aim = *c.Centre("setting.3.more");
    PanelInput at;
    at.pointer = aim;
    c.Frame(at);
    c.Frame(at);
    Check(Seen(c.ui, kCyan, focus, 60, false, 40) == 0 && Seen(c.ui, kCyan, aim, 60, false, 40) > 0,
          "with the laser on the panel only the item aimed at is lit, not the focused one too");
    Check(Is(c.Accept(at), Kind::More, 3), "and A acts on that one, not on the focused one");
}

void Opens() {
    {
        Bench b;  // a panel only just made, with B and the stick already down
        PanelInput down;
        down.back = true;
        down.stick_y = -1;
        Check(Hold(b, down, 60).empty(), "B already down when the panel is made does nothing");
        b.Settle();
        b.Walk(0, -1);
        Check(Is(b.Accept(), Kind::Less, 1), "nor does a stick already leaning: its first push after rest moves one item");
        PanelInput back;
        back.back = true;
        Check(Is(b.Frame(back), Kind::Close, 0), "and B pressed again closes");
    }
    Bench b;
    b.Settle();
    const Point more = *b.Centre("setting.2.more");

    b.ui.Show(PanelTab::Settings);
    PanelInput back;
    back.back = true;
    Check(Hold(b, back, 3).empty(), "B down when the panel opens does nothing");
    Check(Is(Hold(b, back, 1), Kind::Close, 0), "until it is let go and pressed again");

    b.ui.Show(PanelTab::Settings);
    PanelInput pull;
    pull.pointer = more;
    pull.click = true;
    Check(Hold(b, pull, 3).empty(), "a trigger down when the panel opens is no click when it lets go");
    Check(Is(b.Click("setting.2.more"), Kind::More, 2), "and the next pull is one");

    b.ui.Show(PanelTab::Settings);
    PanelInput press;
    press.pointer = more;
    press.accept = true;
    Check(Hold(b, press, 3).empty(), "A down when the panel opens is no click either");
    Check(Is(Hold(b, press, 1), Kind::More, 2), "and the next press is one");

    b.ui.Show(PanelTab::Settings);
    PanelInput lean;
    lean.stick_y = -1;
    Hold(b, lean, 5);
    b.Settle();
    b.Walk(0, -1);
    Check(Is(b.Accept(), Kind::Less, 1), "a stick leaning when the panel opens moves nothing until it has come back to rest");
}

void Repeat() {
    Bench b;
    b.Settle();
    PanelInput held;
    held.stick_y = -1;
    for (int i = 0; i < 90; ++i) b.Frame(held);  // a second
    b.Settle();
    Check(Is(b.Accept(), Kind::Less, 3), "a stick held for a second walks three items: at once, then at 0.45 s and at 0.75 s");
}

void Long() {
    Bench b;
    const std::string words = "A label that goes on and on past the room there is for it beside the buttons, and on again";
    b.view.settings[0].label = words;
    b.view.settings[0].hint = words + " " + words + " " + words;
    b.view.settings[0].value = "0.123456789 and then some more of it than will ever fit";
    b.Settle();
    const auto less = b.ui.Rect("setting.0.less"), more = b.ui.Rect("setting.0.more");
    if (!less || !more) {
        Check(false, "the first row is drawn");
        return;
    }
    const float middle = (*less)[1] + (*less)[3] / 2, top = middle - 57, bottom = middle + 57;  // the row is 116 tall
    const Box words_box{0, top, (*less)[0] - 1, bottom}, value_box{(*less)[0] + 88, top, (*more)[0] - 1, bottom};
    Check(EndsInDots(Letters(b.ui, kText, words_box), (*less)[0] - 15), "a label too long for its room ends in dots");
    const Box second_line{0, middle + 22, (*less)[0] - 1, bottom};
    Check(Letters(b.ui, kTextDim, words_box).size() > Letters(b.ui, kTextDim, second_line).size() + 20 &&
              EndsInDots(Letters(b.ui, kTextDim, second_line), (*less)[0] - 15, 140), "a hint goes on over a second line, which ends in dots");
    Check(EndsInDots(Letters(b.ui, kText, value_box), (*more)[0] - 15), "and a value");

    b.view = Sample();
    b.Settle();
    Check(Letters(b.ui, kText, words_box).size() == 12 && Letters(b.ui, kTextDim, words_box).size() == 32, "text that fits is whole");

    b.view.run_title = "A title so long that it cannot stand on one line of the panel, and goes on over the next line as well as it can";
    b.ui.Show(PanelTab::Run);
    b.Settle();
    const auto title = Letters(b.ui, kCyan, Box{40, 100, 1240, 400});
    float first = 1e9f, last = -1e9f, left = 1e9f, right = 0;
    for (const Box& letter : title) {
        first = std::min(first, letter[1]);
        last = std::max(last, letter[1]);
        left = std::min(left, letter[0]);
        right = std::max(right, letter[2]);
    }
    Check(title.size() > 40 && last - first >= 40, "a long title is set on more than one line");
    Check(left >= 40 + 12 - 1 && right <= 1240 - 12 + 1, "and every line stays inside the list");
}

void Look() {
    Bench b;
    b.Settle();
    ImGuiContext* context = b.ui.context();
    Check(context != nullptr, "the panel has a context of its own");
    if (!context) return;
    ImFontAtlas* atlas = context->IO.Fonts;
    Check(atlas->Fonts.Size == 3, "the atlas holds three fonts");
    if (atlas->Fonts.Size != 3) return;
    const std::span<const std::uint8_t> bytes[]{render::PanelFontRegular(), render::PanelFontMedium(), render::PanelFontLight()};
    bool barlow = true;
    for (int i = 0; i < 3; ++i) {
        const ImFontConfig* source = atlas->Fonts[i]->Sources[0];
        barlow = barlow && source->FontData == bytes[i].data() && source->FontDataSize == static_cast<int>(bytes[i].size()) &&
                 !source->FontDataOwnedByAtlas && std::string(source->Name).find("Barlow") != std::string::npos;
    }
    Check(barlow, "they are Barlow Condensed Regular, Medium and Light, from the bytes in the mod, not owned by the atlas");
    const float regular = atlas->Fonts[0]->LegacySize, medium = atlas->Fonts[1]->LegacySize, light = atlas->Fonts[2]->LegacySize;
    Check(light < regular && regular < medium && light >= 24 && medium <= 44, "hints are the smallest, then text, then tab names and values");

    const ImDrawData* data = b.ui.draw_data();
    Check(data && data->CmdLists.Size > 0 && data->TotalVtxCount > 500 && data->TotalIdxCount > 500, "the frame left draw data with commands");
    bool inside = data != nullptr && data->DisplaySize.x == static_cast<float>(render::kPanelWidth) && data->DisplaySize.y == static_cast<float>(render::kPanelHeight);
    for (int n = 0; data && n < data->CmdLists.Size; ++n)
        for (const ImDrawCmd& cmd : data->CmdLists[n]->CmdBuffer)
            inside = inside && cmd.ClipRect.x >= 0 && cmd.ClipRect.y >= 0 && cmd.ClipRect.z <= 1280 && cmd.ClipRect.w <= 800;
    Check(inside, "it is the size of the picture, and nothing is drawn outside it");

    const Point where{300, 700};
    PanelInput input;
    b.Frame(input);
    Check(Seen(b.ui, kCyan, where, 30, false) == 0, "with no pointer there is no cursor");
    input.pointer = where;
    b.Frame(input);
    Check(Seen(b.ui, kCyan, where, 30, true) > 8, "the cursor, a cyan ring and a dot, is on the last list drawn, above everything");
    Check(Seen(b.ui, kCyan, where, 30, false) == Seen(b.ui, kCyan, where, 30, true), "and on no other");
}

void Quiet() {
    Bench b;
    b.Settle();
    ImGuiContext* context = b.ui.context();
    if (!context) {
        Check(false, "a context to look at");
        return;
    }
    Check(context->IO.IniFilename == nullptr && context->IO.LogFilename == nullptr, "no .ini and no log file");
    const ImGuiPlatformIO& platform = context->PlatformIO;
    Check(!platform.Platform_GetClipboardTextFn && !platform.Platform_SetClipboardTextFn && !platform.Platform_SetImeDataFn &&
              !platform.Platform_OpenInShellFn,
          "no clipboard, no IME and no shell");
    Check(!std::filesystem::exists("imgui.ini") && !std::filesystem::exists("imgui_log.txt"), "and none was written");
}

void Contexts() {
    ImGui::SetCurrentContext(nullptr);
    {
        render::PanelUi ui;
        ui.Frame({}, Sample());
        Check(ImGui::GetCurrentContext() == nullptr, "a panel made and played with no context current leaves none current");
    }
    ImGuiContext* other = ImGui::CreateContext();
    other->IO.DisplaySize = ImVec2(33, 44);
    {
        render::PanelUi ui;
        Check(ImGui::GetCurrentContext() == other && ui.context() != other, "a panel has a context of its own, and the caller's stays current");
        ui.Frame({}, Sample());
        ui.Frame({}, Sample());
        Check(ImGui::GetCurrentContext() == other && other->IO.DisplaySize.x == 33 && other->FrameCount == 0, "playing it does not touch the caller's");
    }
    Check(ImGui::GetCurrentContext() == other, "nor does dropping it");
    ImGui::DestroyContext(other);
}

void ReusePanel() {
    Bench b;
    b.Settle(15);
    const auto still = b.ui.picture();
    b.Frame();
    Check(still && b.ui.picture() == still, "an unchanged panel needs no new image, even while the GPU is busy");
    b.view.settings[0].value = "0.51";
    b.Frame();
    const auto changed = b.ui.picture();
    Check(changed && changed != still, "changing one glyph updates the panel image without a resize");
    PanelInput pointing;
    pointing.pointer = Point{17, 25};
    b.Frame(pointing);
    const auto aimed = b.ui.picture();
    Check(aimed && aimed != changed, "a visible pointer changes the panel image");
    pointing.pointer = Point{18, 26};
    b.Frame(pointing);
    Check(b.ui.picture() != aimed, "the pointer moves independently from the hovered item");
}

void WristGuide() {
    Bench b;
    b.Settle(4);
    const auto settings = b.ui.picture();
    b.ui.WristGuide(true);
    const auto guide = b.ui.picture();
    const int built = b.ui.context()->FrameCount;
    Check(guide && guide != settings && b.ui.draw_data()->TotalVtxCount > 60, "an empty game HUD still shows the map control");
    b.ui.WristGuide(true);
    Check(b.ui.context()->FrameCount == built, "reuse guide geometry between poses");
    Check(b.ui.picture() == guide, "a stationary guide reuses the same texture");
    b.ui.WristGuide(false);
    Check(b.ui.picture() != guide, "a live cargo region gets only the compact map control");
    for (const auto* list : b.ui.draw_data()->CmdLists) {
        bool inside = true;
        for (const auto& v : list->VtxBuffer)
            inside &= v.pos.x >= 0 && v.pos.x <= render::kGuideWidth && v.pos.y >= 0 && v.pos.y <= render::kGuideBar;
        Check(inside, "the map control fits within the submitted strip");
    }
    const auto compact = b.ui.picture();
    b.Settle(3);
    Check(b.ui.picture() != compact && Is(b.Click("setting.2.more"), Kind::More, 2), "return to a working settings panel");
}

void Gear() {
    Bench b;
    b.Settle(4);
    const auto settings = b.ui.picture();
    core::GearList items;
    items.count = core::GearList::kMax;
    items.more = true;
    for (unsigned i = 0; i < items.count; ++i)
        items.rows[i] = {static_cast<std::uint8_t>(88 + i), core::Gear::LongGun, i == 0};
    b.ui.GearWheel(items, 89);
    const auto selected = b.ui.picture();
    const int built = b.ui.context()->FrameCount;
    Check(selected && selected != settings, "the wrist draws its equipment");
    b.ui.GearWheel(items, 89);
    Check(b.ui.context()->FrameCount == built, "reuse selected geometry between poses");
    Check(b.ui.picture() == selected, "a steady equipment wheel reuses the texture");
    items.rows[1].equipped = true;
    b.ui.GearWheel(items, 89);
    Check(b.ui.picture() != selected, "a new equipped slot redraws the wheel");
    const auto held = b.ui.picture();
    b.ui.GearWheel(items, 95);
    Check(b.ui.picture() != held, "the highlight is part of the layout");
    Check(b.ui.picture() != selected, "the selected row changes the highlight");
    for (const auto* draw : b.ui.draw_data()->CmdLists) {
        for (const auto& v : draw->VtxBuffer)
            Check(v.pos.x >= 0 && v.pos.x <= render::kWheelSize && v.pos.y >= 0 && v.pos.y <= render::kWheelSize,
                  "the wheel fits in its own panel crop");
    }
}

void Sight() {
    Bench b;
    b.Settle(3);
    const auto settings = b.ui.picture();
    b.ui.Sight();
    const auto marker = b.ui.picture();
    const int built = b.ui.context()->FrameCount;
    Check(marker && marker != settings && b.ui.draw_data()->TotalVtxCount > 0, "the firearm gets its own marker");
    bool light = false, outline = false;
    for (const auto* list : b.ui.draw_data()->CmdLists) {
        for (const auto& v : list->VtxBuffer) {
            const float x = v.pos.x - 32, y = v.pos.y - 32;
            Check(x*x + y*y <= 7*7, "the sight is one small dot without the outer reticle");
            light |= v.col == kText && x*x + y*y <= 4*4;
            outline |= v.col == IM_COL32(0, 0, 0, 215) && x*x + y*y >= 4*4;
        }
    }
    Check(light && outline, "the centered cue contrasts with a dark sky and bright terrain");
    for (int pose = 1; pose < 90; ++pose) b.ui.Sight();
    Check(b.ui.context()->FrameCount == built, "reuse marker geometry between poses");
    Check(b.ui.picture() == marker, "moving the sight in space needs no new texture");
    b.ui.WristGuide(false);
    Check(b.ui.picture() != marker, "a raised wrist takes over the marker image");
}

// The ink over one point, which must not lie on the seam of two triangles: the darkest black of the triangles that cover it, 0 to 255.
int BlackAt(const ImDrawData& drawn, float x, float y) {
    int most = 0;
    for (const auto* list : drawn.CmdLists) for (int i = 0; i + 2 < list->IdxBuffer.Size; i += 3) {
        const auto corner = [&](int k) { return list->VtxBuffer[list->IdxBuffer[i + k]]; };
        const auto a = corner(0), b = corner(1), c = corner(2);
        const auto side = [&](ImVec2 p, ImVec2 q) { return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x); };
        const float u = side(a.pos, b.pos), v = side(b.pos, c.pos), w = side(c.pos, a.pos);
        if (!((u > 0 && v > 0 && w > 0) || (u < 0 && v < 0 && w < 0)) || (a.col & 0xFFFFFF)) continue;
        most = std::max(most, static_cast<int>(std::min({a.col >> 24, b.col >> 24, c.col >> 24})));
    }
    return most;
}

void ScopeCircle() {
    Bench b;
    b.Settle(3);
    constexpr float half = render::kWheelSize / 2.0f, r = half * .9f;
    b.ui.Scope(.9f);
    for (const auto [x, y] : {std::pair{1.f, 4.f}, {2 * half - 1, 4.f}, {1.f, 2 * half - 4}, {2 * half - 1, 2 * half - 4}, {half + 9, 3.f},
                              {half + 9, half - r - 6}, {half + (r + 6) * .7f, half + (r + 6) * .72f}})
        Check(BlackAt(*b.ui.draw_data(), x, y) == 255, "nothing of the world shows past the circle");
    for (const auto [x, y] : {std::pair{half + 9, half - r + 8}, {half + 40, half + 40}, {half - 9, half + 7}, {half + (r - 8) * .7f, half - (r - 8) * .7f}})
        Check(BlackAt(*b.ui.draw_data(), x, y) == 0, "the whole circle is clear");
    Check(BlackAt(*b.ui.draw_data(), half + r * .8f, half + .3f) == 255 && BlackAt(*b.ui.draw_data(), half + 9, half + .3f) == 0,
          "the cross leaves its middle free");
    const int built = b.ui.context()->FrameCount;
    b.ui.Scope(.9f);
    Check(b.ui.context()->FrameCount == built, "an open scope is not laid out again");
    b.ui.Scope(.9f, false);
    Check(BlackAt(*b.ui.draw_data(), half + r * .8f, half + .3f) == 0 && BlackAt(*b.ui.draw_data(), 1, 4) == 255,
          "without a gun it is the same circle with no cross");
    const auto plain = b.ui.picture();
    b.ui.Scope(.3f, false, true);
    Check(b.ui.picture() != plain, "and from the wheel it says how to close it");
    const auto closes = b.ui.picture();
    b.ui.Scope(.3f, false, true, true);
    Check(b.ui.picture() != closes, "or that the trigger marks");
    core::scope::Marks marked;
    const auto none = b.ui.picture();
    marked.count = 1, marked.at[0] = {.5f, .25f};
    const auto pin = [&] { return BlackAt(*b.ui.draw_data(), half + .3f * half * .5f + .7f, half - .3f * half * .25f - 28.7f); };
    Check(pin() == 0, "nothing stands there yet");
    b.ui.Scope(.3f, false, true, true, marked);
    Check(b.ui.picture() != none && pin() == 255, "a mark shows in the circle at once, with a pin over it");
}

void HudReader() {
    Bench b;
    b.Settle(4);
    b.ui.WristGuide(true);
    const auto guide = b.ui.picture();
    b.ui.ReadHud(0, false, false);
    const auto invite = b.ui.picture();
    Check(invite && invite != guide, "the watch invites a deliberate gesture");
    b.ui.ReadHud(0, false, true);
    Check(b.ui.picture() != invite, "a hand too close to the eyes sees different guidance");
    b.ui.ReadHud(1, false, false);
    const auto empty = b.ui.picture();
    b.ui.ReadHud(1, false, false, true);
    Check(b.ui.picture() != empty, "an outstanding read does not claim this tile has no detail");
    b.ui.ReadHud(25, false, false);
    Check(b.ui.picture() != empty, "the position indicator moves even across empty parts");
    b.ui.ReadHud(1, true, false);
    const auto content = b.ui.picture();
    Check(content != empty, "live content clears the empty area message");
    b.ui.ReadHud(1, true, false);
    Check(b.ui.picture() == content, "a steady reader caption reuses its image");
    for (const auto* list : b.ui.draw_data()->CmdLists) {
        bool inside = true;
        for (const auto& v : list->VtxBuffer)
            inside &= v.pos.x >= 0 && v.pos.x <= render::kGuideWidth && v.pos.y >= 0 && v.pos.y <= render::kGuideHeight;
        Check(inside, "inspection guidance stays within the existing guide crop");
    }
    b.ui.WristGuide(true);
    Check(b.ui.picture() != content, "lowering the wrist restores the map guide");
}

void Renderer() {
    Bench b;
    b.ui.context()->IO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;  // what the renderer does, before the first frame
    b.Settle(4);
    Check(b.ui.draw_data() && b.ui.draw_data()->CmdLists.Size > 0 && b.ui.draw_data()->TotalVtxCount > 500, "with a renderer's flag the frame still draws");
    Check(Is(b.Click("setting.2.more"), Kind::More, 2), "and plays");
}

}  // namespace

int main() {
    Clicks();
    Tabs();
    Marks();
    Explained();
    Back();
    Stick();
    Hover();
    LongList();
    Controls();
    Void();
    Inside();
    Aimed();
    Opens();
    Repeat();
    Long();
    Look();
    Quiet();
    Contexts();
    ReusePanel();
    WristGuide();
    Sight();
    ScopeCircle();
    Gear();
    HudReader();
    if (render::PanelUi probe; probe.context()) Renderer();
    std::printf(g_failures ? "panel ui: %d checks failed\n" : "panel ui: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
