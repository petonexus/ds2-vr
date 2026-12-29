// The forms of the picture on the panel: the group that names them, and the strip low in the view that changes them by the laser or by
// the stick, marks the best and gives the panel back.
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

#include "panel_bench.h"
#include "render/middle_ways.h"

namespace {
using namespace panel_test;
using core::UiLanguage;
using ds2::PictureForm;

const std::string kNew = std::string(std::ranges::find(core::kIdeas, true, &core::IdeaRow::row)->name) + ".less";  // the first row of the group after it
constexpr ds2::PictureNow kNow{.offered = true, .pairs = 30, .card = 87, .drawn = 90, .drawn_px = {1432, 1616}, .dlss_px = {1792, 2016}, .headset_px = {2688, 2880}};

struct Compared : Bench {
    ds2::PictureNow now = kNow;
    Compared() {
        ds2::ChoosePictureForm(ds2::kPictureForms.front());
        each = [this] { panel->SetPicture(now); };  // as the session does, before the next Follow
        Frame();
    }
    ~Compared() { ds2::ChoosePictureForm(ds2::kPictureForms.front()); }
    bool OnView(const std::string& name) { return Ask("panel where " + name).Find("ok")->yes; }
    void Start() {
        OpenIt();
        Click("group.4");
        Click("compare.start");
        Check(panel->comparing() && Ask("panel").Find("comparing")->yes, "the strip opens from the group");
    }
    void Stick(float x, float y = 0, int frames = 3) {
        hands.input.right.stick_x = x;
        hands.input.right.stick_y = y;
        Frames(frames);
    }
    void Push(float x, int frames = 3) {
        Stick(x, 0, frames);
        Stick(0);
    }
    void Press(bool xr::HandInput::* button, int frames = 3) {
        hands.input.right.*button = true;
        Frames(frames);
        hands.input.right.*button = false;
        Frames(3);
    }
    void LowerArm() { hands.pose.right.aim.tracked = false, Frames(3); }
};

// Degrees below the level of the eyes at which a named item stands.
float Below(Bench& bench, const std::string& name) {
    const auto where = bench.Ask("panel where " + name);
    Check(where.Find("ok")->yes, name + " has a place");
    const auto& at = where.Find("at")->items;
    const auto head = core::HeadFromEyes(*bench.eyes).position;
    const float x = static_cast<float>(at[0].number) - head.x, y = static_cast<float>(at[1].number) - head.y, z = static_cast<float>(at[2].number) - head.z;
    return std::atan2(-y, std::hypot(x, z)) * 180 / std::numbers::pi_v<float>;
}

void NothingToCompare() {
    Compared bench;
    bench.now.offered = false;
    bench.Frame();
    bench.OpenIt();
    Check(bench.OnView("group.4") && !bench.OnView("group.5") && !bench.Ask("panel").Find("comparing")->yes, "without frames of the mod there is no such group");
    bench.now.offered = true;
    bench.Frames(2);
    Check(bench.OnView("group.5"), "it comes when they do, before the last one, what is new");
    bench.Click("group.4");
    bench.Click("compare.start");
    bench.now.offered = false;
    bench.Frames(4);
    Check(!bench.panel->comparing() && bench.open && bench.OnView(kNew) && !bench.OnView("group.5"), "and when they end, the strip is the panel again");
}

void DevRates() {
    Bench bench;
    ds2::PictureNow frame{.pairs = 30};
    bench.panel->SetPicture(frame, 11'111'111);
    const auto shown = [&] { return bench.Ask("panel").Find("performance_told")->text; };
    Check(shown().empty(), "no readout while the panel is closed");
    bench.OpenIt();
    Check(shown() == "30 real pairs/s  ·  OpenXR 90 Hz", "stereo has separate game and OpenXR rates");
    bench.panel->SetPicture(frame, 8'333'333);
    Check(shown().ends_with("120 Hz"), "changing only the OpenXR period updates the readout");
    frame.offered = true;
    frame.pairs = 24;
    bench.panel->SetPicture(frame, 13'888'889);
    bench.Ask("panel set ui_language 1");
    Check(shown() == "24 pares reais/s  ·  OpenXR 72 Hz", "generated frames do not increase the real pair count");
    bench.panel->SetPicture(frame, 33'333'333);
    Check(shown().ends_with("OpenXR -- Hz"), "the game period is not the headset refresh");
    bench.panel->SetPicture({}, 12'500'000);
    Check(shown() == "-- pares reais/s  ·  OpenXR 80 Hz", "a missing game sample has no invented frame rate");
}

void Names() {
    Compared bench;
    bench.OpenIt();
    bench.Click("group.4");
    Check(!bench.OnView("setting.0.less") && bench.OnView("compare.form.0") && bench.OnView("compare.form.1"), "the group has the forms alone");
    bench.Click("compare.form.1");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[1], "a click on a form uses it");
    const auto told = "panel: picture: " + std::string(ds2::PictureFormKey(ds2::kPictureForms[1]));
    Check(std::ranges::count(bench.said, told) == 1, "and the log says so");
    bench.Click("compare.form.1");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[1] && std::ranges::count(bench.said, told) == 1, "a click on the one in use does nothing");
    ds2::ChoosePictureForm(ds2::kPictureForms[0]);  // a trial, not the panel
    bench.Frames(2);
    bench.Click("compare.form.1");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[1], "the layout follows a form that something else chose");
}

void OneViewInput(UiLanguage language) {
    Compared bench;
    const bool pt = language == UiLanguage::Portuguese;
    if (pt) bench.Ask("panel set ui_language 1");
    ds2::ChoosePictureForm(PictureForm::OneEye);
    bench.now.measured_single = {1792, 2016};
    bench.OpenIt();
    bench.Click("setting.6.more");  // The scale opens the comparison strip.
    Check(bench.panel->comparing(), "the size is shown on the scale strip");
    const auto one = bench.Ask("panel").Find("form_told")->text;
    Check(one.find(pt ? "Medição · 1 vista 1792 x 2016" : "Measured · 1 view 1792 x 2016") != std::string::npos &&
              one.find(pt ? "Cada olho" : "Each eye") == std::string::npos,
          "one input has no second measured eye: " + one);
    ds2::ChoosePictureForm(PictureForm::Sharp);
    bench.now.measured_single = {};
    bench.now.measured_px = {1432, 1440, 1616};
    bench.Frames(2);
    const auto two = bench.Ask("panel").Find("form_told")->text;
    Check(two.find(pt ? "Cada olho: Medição E 1432 / D 1440 x 1616" : "Each eye: Measured L 1432 / R 1440 x 1616") != std::string::npos,
          "a two-view measurement still names both eyes: " + two);
}

void Place() {
    Compared bench;
    bench.OpenIt();
    const auto whole = bench.panel->plane();
    bench.eyes = core::EyePair{{{0, std::sqrt(.5f), 0, std::sqrt(.5f)}, {1, 1.6f, 2.03f}}, {{0, std::sqrt(.5f), 0, std::sqrt(.5f)}, {1, 1.6f, 1.97f}}};  // he turned to the left
    bench.Click("group.4");
    Check(core::Length(bench.panel->plane().pose.position - whole.pose.position) == 0, "the panel stays where it opened");
    bench.Click("compare.start");
    const auto strip = bench.panel->plane();
    Check(strip.pose.position.x < 0 && std::abs(strip.pose.position.z - 2) < .01f, "the strip stands where he looks when it begins");
    for (const char* name : {"compare.previous", "compare.next", "compare.best", "compare.back"}) {
        const float below = Below(bench, name);
        Check(below > 22 && below < 31, std::string(name) + " stands low in the view: " + std::to_string(below));
    }
    bench.Click("compare.back");
    Check(!bench.panel->comparing() && bench.OnView("compare.start"), "the panel comes back on the same group");
    Check(bench.panel->plane().pose.position.x < 0 && bench.panel->plane().pose.position.y > strip.pose.position.y, "before him, at its own height");
}

void Laser() {
    Compared bench;
    bench.Start();
    Check(!bench.OnView("tab.settings") && !bench.OnView("close"), "nothing else of the panel is on view");
    bench.Click("compare.next");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[1], "the laser goes to the next form");
    bench.Click("compare.previous");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[0], "and to the one before");
    bench.Click("compare.previous");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms.back(), "before the first comes the last");
    bench.Click("compare.best");
    Check(bench.panel->TakeBest() == ds2::kPictureForms.back() && !bench.panel->TakeBest(), "and marks the best, once");
}

void WithoutLaser() {
    Compared bench;
    bench.Start();
    bench.LowerArm();
    for (std::size_t i = 1; i <= ds2::kPictureForms.size(); ++i) {
        bench.Push(1, 90);
        Check(ds2::CurrentPictureForm() == ds2::kPictureForms[i % ds2::kPictureForms.size()], "a push to the right is one step, however long it lasts, and after the last comes the first");
    }
    bench.Push(-1);
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms.back(), "a push to the left goes back");
    bench.Stick(1);
    const auto form = ds2::CurrentPictureForm();
    bench.Stick(.45f);
    bench.Stick(1);
    bench.Stick(0, 1);
    bench.Stick(1);
    Check(ds2::CurrentPictureForm() == form, "a stick that has not been back near the centre is still the same push");
    bench.Stick(0);
    bench.Push(.5f);
    bench.Stick(0, 1), bench.Stick(0);
    Check(ds2::CurrentPictureForm() == form, "a half push is none, nor is one up");
    Check(bench.game.input.right.stick_x == 0 && !bench.game.input.right.primary, "the game sees nothing of it");

    bench.Press(&xr::HandInput::primary, 60);
    Check(bench.panel->TakeBest() == form && !bench.panel->TakeBest(), "A marks the best once, however long it is held");
    bench.Press(&xr::HandInput::primary);
    Check(!bench.panel->TakeBest(), "nor again while the strip says that it is saved");
    bench.Push(1), bench.Push(-1);
    bench.Press(&xr::HandInput::primary);
    Check(bench.panel->TakeBest() == form && bench.panel->comparing(), "after another form it can be marked again");

    bench.Press(&xr::HandInput::secondary, 60);
    Check(bench.open && !bench.panel->comparing(), "B gives the panel back, and one press does not close that too");
    bench.Press(&xr::HandInput::secondary);
    Check(!bench.open, "the next one does");
}

// Through all of them and back to the first: each can be marked with A and stays when B gives the panel back.
void EachForm() {
    Compared bench;
    bench.Start();
    const auto visit = [&](float way, PictureForm form) {
        const auto name = std::string(ds2::PictureFormKey(form));
        bench.LowerArm();
        if (way != 0) bench.Push(way);
        Check(ds2::CurrentPictureForm() == form, "one push goes to " + name);
        for (const int eye : {0, 1}) Check(render::MiddleWays::OnPixels(eye), "the middle stands on the image's pixels: " + name);
        bench.Press(&xr::HandInput::primary);
        Check(bench.panel->TakeBest() == form, "A marks " + name);
        bench.Press(&xr::HandInput::secondary);
        Check(bench.open && !bench.panel->comparing() && ds2::CurrentPictureForm() == form, "B gives the panel back and leaves " + name);
        bench.hands.pose.right.aim.tracked = true, bench.Frames(3);
        bench.Click("compare.start");
        Check(bench.panel->comparing(), "and the strip opens again");
    };
    visit(0, PictureForm::Sharp), visit(1, PictureForm::Whole), visit(1, PictureForm::OneEye);
    visit(-1, PictureForm::Whole), visit(-1, PictureForm::Sharp);
}

// The form that he chose is not to be had: the strip and the group say why, how far off it is and what helps.
void Refused() {
    Compared bench;
    bench.Start();
    while (ds2::CurrentPictureForm() != ds2::PictureForm::Whole) bench.Push(1);  // the one that needs room
    const auto strip = [&](ds2::WholeNeeds room, bool changing = false) {
        bench.now.full = true, bench.now.changing = changing, bench.now.room = room;
        bench.Frames(2);
        return bench.Ask("panel").Find("form_told")->text;
    };
    const auto has = [](const std::string& all, std::string_view words) { return all.find(words) != std::string::npos; };
    const auto full = strip({752, 900});
    Check(has(full, "148 MB short on the card") && has(full, "close other programs | Not on: ") && has(full, "Balanced for now"), "too little room is told with what it lacks: " + full);
    const auto soon = strip({1200, 900});
    Check(has(soon, "it comes back soon") && !has(soon, "close other"), "once there is room again nothing is asked of him: " + soon);
    const auto refused = strip({1200, 900, true});
    Check(has(refused, "the card refused it") && has(refused, "open the game again"), "a card that refused it is another matter: " + refused);
    Check(has(strip({752, 900}, true), "changing | Both eyes"), "and nothing is said before the change is over");
    bench.Push(1);
    Check(ds2::CurrentPictureForm() == PictureForm::OneEye, "the failing maker belongs to Performance");
    for (const bool refused_map : {false, true}) {
        const auto failed = strip({752, 0, refused_map, true}, true);
        Check(has(failed, "One Eye failed") && has(failed, "2 views") && has(failed, "GPU load") &&
              has(failed, "switch profiles and back") && !has(failed, "changing") && !has(failed, "comes back soon"),
              "the maker failure must win even while the optional map is unavailable: " + failed);
    }
}

// Simulate a busy queue by withholding Drew. Only the pointer may differ from the submitted image.
void BusyPanel() {
    Compared bench;
    auto& panel = *bench.panel;
    bench.OpenIt();
    bench.Point("tab.settings");
    bench.Frames(30);
    Check(!panel.CanKeep(), "a new opening cannot show the previous owner of the panel swapchain");
    panel.Drew();
    const auto image = panel.ui().picture();
    bench.hands.pose.right.aim.pose.position.x += .004f;
    bench.Frame();
    Check(panel.ui().picture() != image && panel.CanKeep(), "the displayed page survives a busy frame of pointer movement");
    bench.Click("tab.controls");
    Check(panel.ui().tab() == render::PanelTab::Controls && !panel.CanKeep(), "a tab change takes effect without keeping the old page");
    bench.Frames(5);
    Check(!panel.CanKeep(), "an unsubmitted page never becomes eligible by itself");
    panel.Drew();
    bench.Click("tab.settings");
    bench.Click("group.4");
    Check(!panel.CanKeep(), "another group is another page");
    panel.Drew();
    bench.Click("compare.start");
    Check(panel.comparing() && !panel.CanKeep(), "a strip cannot show the whole panel");
    panel.Drew();
    bench.Press(&xr::HandInput::secondary);
    Check(bench.open && !panel.comparing() && !panel.CanKeep(), "B keeps working and the strip cannot replace a full panel");
    panel.Drew();
    bench.Menu(100);
    Check(!bench.open && !panel.CanKeep(), "a closed panel gives up its image");
    bench.OpenIt();
    Check(!panel.CanKeep(), "the same group in a later opening still needs its first draw");
}

void Closes() {
    Compared bench;
    bench.Start();
    bench.Push(1);
    bench.Menu(100);
    Check(!bench.open && !bench.panel->comparing() && !bench.Ask("panel").Find("comparing")->yes, "the menu button closes everything");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[1], "the form stays");
    bench.OpenIt();
    Check(!bench.panel->comparing() && bench.OnView("compare.start"), "it opens again as the whole panel, on the same group");
    bench.Click("compare.start");
    bench.Ask("panel close");
    bench.Frames(2);
    Check(!bench.open && !bench.panel->comparing(), "and the command closes the strip too");
    Check(bench.Kept(bench.folder / "fit.json").empty(), "nothing of it goes to the file of the fit");
}

// The language stands right after what he fits, with the forms and without them, and the settings have no other row but what is new.
void BesideTheLanguage() {
    Compared bench;
    bench.OpenIt();
    for (const bool offered : {true, false}) {
        bench.now.offered = offered, bench.Frames(3);
        bench.Click("group.3");
        for (int i = 0; i < 300 && !bench.OnView("language.more"); ++i) bench.hands.input.right.stick_y = -1, bench.Frame();
        bench.hands.input.right.stick_y = 0, bench.Frames(30);
        bench.Click("language.more");
        Check(bench.Ask("panel").Find("language")->text == "pt-BR", "the language is changed");
        bench.Click("language.less");
        Check(bench.Ask("panel").Find("language")->text == "en", "and back");
        const auto language = bench.Ask("panel where language.less").Find("name")->text;
        bench.Click(offered ? "group.5" : "group.4");
        const auto first = bench.Ask("panel where " + kNew).Find("name")->text;
        const auto number = [](const std::string& name) { return std::stoi(name.substr(name.find('.') + 1)); };
        Check(number(first) > number(language) && number(first) - number(language) <= static_cast<int>(core::kIdeas.size()), "what is new comes right after it");
    }
}

// What is held as the strip begins is no press on it.
void Held() {
    Compared bench;
    bench.OpenIt();
    bench.Click("group.4");
    bench.LowerArm();
    bench.Stick(1);  // it only shows the focus, which is on "Compare" already
    bench.hands.input.right.primary = true;
    bench.Frames(20);
    Check(bench.panel->comparing() && !bench.panel->TakeBest(), "the A that begins it marks nothing");
    Check(ds2::CurrentPictureForm() == ds2::kPictureForms[0], "nor does the stick that leans meanwhile change the form");
    bench.hands.input.right.primary = false;
    bench.Stick(0);
    bench.Press(&xr::HandInput::primary);
    bench.Push(1);
    Check(bench.panel->TakeBest() == ds2::kPictureForms[0] && ds2::CurrentPictureForm() == ds2::kPictureForms[1], "once they were let go both do");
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

void Prepared(UiLanguage language) {
    ds2::ChoosePictureForm(ds2::kPictureForms.front());
    Bench bench(false);
    Write(bench.folder / "fit.json", language == UiLanguage::Portuguese ? R"({"version": 4, "ui_language": 1})" : R"({"version": 4})");
    bench.Start();
    auto& ui = bench.panel->ui();
    ImGui::SetCurrentContext(ui.context());
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGui::SetCurrentContext(nullptr);
    for (const auto tab : {render::PanelTab::Settings, render::PanelTab::Run, render::PanelTab::Controls}) {
        bench.panel->Lay(tab);
        Unsent(ui);
    }
    int late = 0;
    ds2::PictureNow now = kNow;
    bench.each = [&] { late += Unsent(ui), bench.panel->SetPicture(now); };
    bench.panel->SetPicture(now);
    bench.OpenIt();
    bench.Click("group.4");
    Check(late == 0, "the group needs no new letter: " + std::to_string(late));
    bench.Click("compare.start");
    for (int turn = 0; turn < 2; ++turn) {
        for (unsigned digit = 0; digit < 10; ++digit) {
            now = {true, digit % 4 == 0, digit % 4 == 1, digit % 4 == 2, {digit * 11, digit * 22, digit % 3 == 0}, digit * 11, static_cast<int>(digit * 11), static_cast<int>(99 - digit * 11), {digit, digit}, {digit, digit}, {digit, digit}};
            bench.Frames(2);
        }
        for (std::size_t i = 0; i < ds2::kPictureForms.size(); ++i) bench.Click("compare.best"), bench.Click("compare.next");
        Check(late == 0, "nor does the strip, in either language: " + std::to_string(late));
        bench.Ask(language == UiLanguage::Portuguese ? "panel set ui_language 0" : "panel set ui_language 1");
    }
}

}  // namespace

int main() {
    DevRates();
    BusyPanel();
    NothingToCompare();
    Names();
    OneViewInput(UiLanguage::English);
    OneViewInput(UiLanguage::Portuguese);
    Place();
    Laser();
    WithoutLaser();
    EachForm();
    Refused();
    Closes();
    BesideTheLanguage();
    Held();
    Prepared(UiLanguage::English);
    Prepared(UiLanguage::Portuguese);
}
