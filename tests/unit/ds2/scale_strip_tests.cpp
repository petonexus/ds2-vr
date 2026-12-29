// The render scale on the strip: a click on its row takes the panel out of the picture, and from there the stick or the laser goes on.
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

#include "ds2/eyes.h"
#include "ds2/player_fit.h"
#include "panel_bench.h"

namespace {
using namespace panel_test;
using core::UiLanguage;

constexpr const char *kLess = "setting.6.less", *kMore = "setting.6.more";

struct Scaled : Bench {
    ds2::PictureNow now{.pairs = 30, .card = 87, .drawn = 60, .drawn_px = {1072, 1208}};  // of OFXR or of no made frames: nothing to compare
    Scaled() {
        ds2::ChoosePictureForm(ds2::kPictureForms.front());
        each = [this] { panel->SetPicture(now); };
        Frame();
        OpenIt();
    }
    ~Scaled() { ds2::ChoosePictureForm(ds2::kPictureForms.front()); }
    bool OnView(const std::string& name) { return Ask("panel where " + name).Find("ok")->yes; }
    float Scale() { return Fit("render_scale_percent"); }
    void Start() {
        Click(kMore);
        Check(panel->comparing() && Ask("panel").Find("comparing")->yes && Scale() == 65, "a click on the scale takes its step and leaves the strip");
    }
    void Push(float x, int frames = 3) {
        hands.input.right.stick_x = x, Frames(frames);
        hands.input.right.stick_x = 0, Frames(3);
    }
    void Press(bool xr::HandInput::* button) {
        hands.input.right.*button = true, Frames(60);
        hands.input.right.*button = false, Frames(3);
    }
};

void Laser() {
    Scaled bench;
    const float height = bench.panel->plane().pose.position.y;
    bench.Start();
    Check(!bench.OnView("tab.settings") && !bench.OnView("close") && !bench.OnView("compare.next") && !bench.OnView("compare.best"), "nothing else is on view");
    Check(bench.panel->plane().pose.position.y < height, "it stands lower than the panel");
    for (const char* name : {kLess, kMore, "compare.back"}) {
        const auto where = bench.Ask(std::string("panel where ") + name);
        const auto& at = where.Find("at")->items;
        const auto head = core::HeadFromEyes(*bench.eyes).position;
        const double below = std::atan2(head.y - at[1].number, std::hypot(at[0].number - head.x, at[2].number - head.z)) * 180 / std::numbers::pi;
        Check(where.Find("full")->yes && below > 22 && below < 31, std::string(name) + " stands low in the view: " + std::to_string(below));
    }
    bench.Click(kMore);
    Check(bench.Scale() == 70 && ds2::EyeScale() == .7f && bench.panel->comparing(), "the laser goes on there");
    bench.Click(kLess);
    bench.Click(kLess);
    Check(bench.Scale() == 60 && ds2::EyeScale() == .6f, "and back");
    Check(Parse(bench.Kept(bench.folder / "fit.json")).Find("render_scale_percent")->number == 60, "and the file keeps it");
    bench.Click("compare.back");
    Check(bench.open && !bench.panel->comparing() && bench.OnView(kLess) && bench.OnView("setting.4.less"), "the panel comes back on the same group");
    bench.Click("setting.4.more");
    Check(!bench.panel->comparing(), "no other row does this");
}

void Stick() {
    Scaled bench;
    bench.Start();
    bench.hands.pose.right.aim.tracked = false, bench.Frames(3);
    bench.Push(1, 90);
    Check(bench.Scale() == 70, "a push to the right is one step, however long it lasts");
    bench.Push(-1);
    Check(bench.Scale() == 65, "a push to the left takes it back");
    for (int i = 0; i < 9; ++i) bench.Push(1);
    Check(bench.Scale() == 100 && bench.panel->comparing(), "it ends at 100");
    bench.Press(&xr::HandInput::primary);
    Check(bench.Scale() == 100 && bench.panel->comparing() && !bench.panel->TakeBest(), "A does nothing: a scale has no best");
    bench.Press(&xr::HandInput::secondary);
    Check(bench.open && !bench.panel->comparing(), "B gives the panel back, and one press does not close that too");
}

// What began it is no press on the strip, and what closes the panel closes the strip.
void Edges() {
    Scaled bench;
    bench.Point(kMore);
    bench.Pull(.9f, 40);
    Check(!bench.panel->comparing() && bench.Scale() == 60, "a click counts when the trigger is let go");
    bench.hands.input.right.stick_x = 1;
    bench.Pull(0, 40);
    Check(bench.panel->comparing() && bench.Scale() == 65, "the stick that leans as the strip begins is no push on it");
    bench.hands.input.right.stick_x = 0, bench.Frames(3);
    bench.Push(1);
    Check(bench.Scale() == 70, "the next one is");
    bench.Menu(100);
    Check(!bench.open && !bench.Ask("panel").Find("comparing")->yes, "the menu button closes everything");
    bench.OpenIt();
    Check(!bench.panel->comparing() && bench.OnView(kMore), "and it opens again as the whole panel");
    bench.Ask("panel set render_scale_percent 80");
    bench.Frames(3);
    Check(!bench.panel->comparing(), "a command changes the scale and leaves the panel");
}

// Beside the forms: each strip is its own, and the end of what can be compared does not end this one.
void BesideTheForms() {
    Scaled bench;
    bench.now.offered = true;
    bench.Frames(2);
    bench.Start();
    const auto form = ds2::CurrentPictureForm();
    bench.Push(1);
    Check(ds2::CurrentPictureForm() == form && bench.Scale() == 70, "the stick changes the scale and not the form");
    bench.now.offered = false;
    bench.Frames(3);
    Check(bench.panel->comparing() && bench.OnView(kLess), "it stays without anything to compare");
    bench.now.offered = true;
    bench.Click("compare.back");
    bench.Click("group.4");
    bench.Click("compare.start");
    Check(bench.OnView("compare.next") && !bench.OnView(kLess), "the strip of the forms is as it was");
    bench.Push(1);
    Check(ds2::CurrentPictureForm() != form && bench.Scale() == 70, "and changes the form and not the scale");
}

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

// No letter of the strip is new to the graphics card when it comes.
void Prepared(UiLanguage language) {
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
    unsigned digit = 0;
    bench.each = [&] {
        late += Unsent(ui);
        digit = (digit + 1) % 10;
        bench.panel->SetPicture({.pairs = digit * 11, .card = static_cast<int>(digit * 11), .drawn_px = {digit * 111, digit * 1111}});
    };
    bench.OpenIt();
    bench.Click(kMore);
    Check(bench.panel->comparing(), "the strip is on view");
    for (int turn = 0; turn < 2; ++turn) {
        for (int i = 0; i < 9; ++i) bench.Click(kMore);
        for (int i = 0; i < 11; ++i) bench.Click(kLess);
        bench.Ask(language == UiLanguage::Portuguese ? "panel set ui_language 0" : "panel set ui_language 1");
    }
    Check(late == 0, "the strip needs no new letter, in either language: " + std::to_string(late));
}

}  // namespace

int main() {
    ds2::UseOwnRenderScale(false);
    Laser();
    Stick();
    Edges();
    BesideTheForms();
    Prepared(UiLanguage::English);
    Prepared(UiLanguage::Portuguese);
    std::puts("scale_strip: all passed");
}
