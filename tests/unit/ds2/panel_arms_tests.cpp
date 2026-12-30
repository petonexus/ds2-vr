// A player can measure both sides once, while the game receives no input.
#include "panel_bench.h"

namespace {

using namespace panel_test;

void Spread(Bench& b) {
    b.hands.pose.left.grip.pose.position = {.40f, 1.42f, 2.02f};
    b.hands.pose.right.grip.pose.position = {1.70f, 1.42f, 2.02f};
}

void Measure(core::UiLanguage language, bool player) {
    const bool pt = language == core::UiLanguage::Portuguese;
    Bench b(false);
    const auto file = b.folder / "fit.json";
    core::Fit prior;
    prior.SetLanguage(language);
    prior.Set(core::FitKey::CameraHeight, 3);
    if (player) {
        prior.Player().guided = true;
        prior.Player().vr_controller_compatibility = false;
    }
    Write(file, prior.Json());
    b.Start();
    if (player) b.panel->Welcome(language);
    b.OpenIt();
    Check(!b.panel->ui().Rect("arms.measure"), "absent outside the body group");
    b.Click("group.1");
    const auto note = [&] { return b.Ask("panel").Find("arms_note")->text; };
    Check(b.panel->ui().FullyVisible("arms.measure") && b.panel->ui().FullyVisible("arms.reset") &&
          note().find("45 cm") != std::string::npos, "the two actions and old reach are visible without scrolling");
    Spread(b);
    b.Frames(104);
    Check(b.Kept(file) == prior.Json(), "stretching while reading does not measure");
    b.Click("arms.measure");
    b.Frames(60);
    Check(b.Kept(file) == prior.Json() && note().find(pt ? "parados" : "still") != std::string::npos, "hold instruction before commit");
    b.hands.pose.left.grip.tracked = false;
    b.Frame();
    Check(note().find(pt ? "controles" : "controllers") != std::string::npos, "tracking feedback");
    b.hands.pose.left.grip.tracked = true;
    b.Frames(60);
    Check(b.Kept(file) == prior.Json(), "two partial samples never add up");
    b.panel->TakeTick();
    b.Frames(40);
    Check(b.panel->TakeTick().Any(), "the player feels completion");
    Check(!b.panel->PendingRecenter(), "the camera centre has not changed");
    Check(note().find(pt ? "36 cm à esquerda e 42 cm à direita" : "36 cm left and 42 cm right") != std::string::npos &&
          note().find(pt ? "cotovelos" : "elbows") != std::string::npos,
          "display the actual activation distances");
    auto expected = prior;
    expected.SetArmReach({{60, 70}});
    Check(b.Kept(file) == expected.Json() && ds2::PlayerFit() == expected, "only the new reach changes on disk and in play");
    b.hands.pose.right.grip.pose.position.x = 1.8f;
    b.Frames(100);
    Check(b.Kept(file) == expected.Json(), "one measurement per request");
    b.Click("arms.measure");
    b.Frames(38);
    b.Click("arms.measure");  // Cancel
    b.Frames(100);
    Check(b.Kept(file) == expected.Json(), "cancel keeps a prior fit");
    b.Click("arms.measure");
    b.Click("group.0");
    b.Frames(100);
    b.Click("group.1");
    Check(b.Kept(file) == expected.Json(), "changing group cancels the measurement");
    b.Click("arms.measure");
    b.now += 15'000;
    b.Frame();
    Check(note().find(pt ? "esgotado" : "ran out") != std::string::npos && b.Kept(file) == expected.Json(),
          "a timeout does not replace a prior measurement");
    b.Click("arms.measure");
    b.hands.input.right.secondary = true;
    b.Frames(3);
    Check(!b.open && !b.game.input.right.secondary, "B dismisses the panel without reaching the game");
    b.hands.input.right.secondary = false;
    b.Frames(4);
    b.OpenIt();
    b.Frames(110);
    Check(b.Kept(file) == expected.Json(), "a cancelled request does not resume on the next opening");
    b.panel.reset();
    b.Start();
    if (player) b.panel->Welcome(language);
    b.OpenIt();
    b.Click("group.1");
    Check(note().find("42 cm") != std::string::npos && ds2::PlayerFit() == expected, "new session remembers the reach");
    b.Click("arms.measure");
    b.Frames(110);
    Check(ds2::PlayerFit().arm_reach() == core::ArmReach{{60, 80}}, "deliberate remeasurement");
    b.Click("arms.reset");
    Check(note().find("45 cm") != std::string::npos && b.Kept(file) == prior.Json() && ds2::PlayerFit() == prior, "fall back to the old gesture");
}

void UnreadableFile() {
    Bench b(false);
    const auto file = b.folder / "fit.json";
    Write(file, "{broken");
    b.Start();
    b.panel->Welcome(core::UiLanguage::English);
    b.OpenIt();
    b.Click("tab.settings");  // An unreadable file opens the first-run guide.
    b.Click("group.1");
    b.Click("arms.measure");
    Spread(b);
    b.Frames(110);
    Check(b.Kept(file) == "{broken" && !ds2::PlayerFit().arm_reach().measured(), "no replacement of unreadable settings");
}

}  // namespace

int main() {
    for (auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese})
        for (bool player : {true, false}) Measure(language, player);
    UnreadableFile();
    std::puts("panel arms: ok");
}
