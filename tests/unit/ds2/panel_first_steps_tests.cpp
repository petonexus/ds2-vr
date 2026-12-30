// The guide of the first steps: it opens by itself once, for a player, and is a page of the panel from then on.
#include "core/pair_pace.h"
#include "decima/fsr_choice.h"
#include "ds2/eyes.h"
#include "ds2/issues.h"
#include "ds2/panel_copy.h"
#include "ds2/player_fit.h"
#include "loader/dll/player_options.h"
#include "panel_bench.h"

namespace {

using namespace panel_test;

std::string Tab(Bench& bench) { return bench.Ask("panel").Find("tab")->text; }

void OpensByItselfOnce() {
    Bench bench;
    bench.Frames(400);
    Check(!bench.open, "development never sees the guide by itself");
    bench.panel->Welcome(core::UiLanguage::Portuguese);
    bench.eyes.reset();
    bench.Frames(400);
    Check(!bench.open, "nor does a headset that nobody wears");
    bench.eyes = Eyes();
    bench.Frames(200);
    Check(!bench.open, "the player has a moment to look around");
    bench.Frames(100);
    Check(bench.open && Tab(bench) == "guide", "then the guide is there");
    Check(bench.Ask("panel").Find("language")->text == "pt-BR", "in the language of the PC, for a player with no fit yet");
    Check(!bench.game.input.right.primary, "and the game is given hands at rest");
    bench.hands.input.right.secondary = true;
    bench.Frames(3);
    bench.hands.input.right.secondary = false;
    bench.Frames(400);
    Check(!bench.open, "B closes it, and it does not come back");
    bench.OpenIt();
    Check(Tab(bench) == "settings", "the panel opens on its settings the next time");
    bench.Click("tab.guide");
    Check(Tab(bench) == "guide", "and the guide is one of its pages");
    Check(!bench.Ask("panel where tab.run").Find("ok")->yes, "a player with nothing to try has no tab for it");
    bench.panel->Flush();

    bench.Start();
    bench.panel->Welcome(core::UiLanguage::English);
    bench.open = false;
    bench.Frames(600);
    Check(!bench.open, "a second start of the game goes without it");
    Check(bench.Ask("panel").Find("language")->text == "pt-BR", "and keeps the language");
}

void WheelLesson(core::UiLanguage language) {
    Bench bench;
    bench.panel->Welcome(language);
    bench.Frames(400);
    const auto skip = bench.Ask("panel where wheel.skip");
    Check(skip.Find("ok")->yes && skip.Find("full")->yes, "skip the wheel lesson without scrolling");
    bench.Click("wheel.skip");
    const auto file = bench.folder / "fit.json";
    Check(bench.Kept(file).find("\"wheel_tutorial\": 3") != std::string::npos, "the wheel alone was skipped");
    bench.Menu(100);
    bench.panel->Flush();
    bench.Start();
    bench.panel->Welcome(language);
    bench.Frames(400);
    Check(!bench.open, "skipping the wheel and closing the guide are remembered");
    bench.OpenIt();
    bench.Click("tab.guide");
    bench.Click("wheel.replay");
    Check(ds2::PlayerFit().WheelTutorial() == 0 && bench.Kept(file).find("wheel_tutorial") == std::string::npos,
          "replay from the Guide without restarting the game");
    bench.panel->SetWheelTutorial(1);
    bench.Frames(3);
    bench.Click("wheel.replay");
    Check(ds2::PlayerFit().WheelTutorial() == 0, "a missed invitation can be replayed before any equipment is chosen");
    bench.panel->SetWheelTutorial(2);
    bench.Frames(3);
    Check(ds2::PlayerFit().WheelTutorial() == 2 && bench.Kept(file).find("\"wheel_tutorial\": 2") != std::string::npos,
          "the weapon shortcut is pending in the session and on disk");
    bench.Click("wheel.replay");
    Check(ds2::PlayerFit().WheelTutorial() == 0, "replay before learning the weapon shortcut");
    bench.panel->SetWheelTutorial(2);
    bench.Frames(3);
    bench.Click("wheel.skip");
    Check(ds2::PlayerFit().WheelTutorial() == 3, "skip a pending shortcut");
    bench.Ask("panel set tips_when 0");
    bench.Frames(3);
    Check(!bench.Ask("panel where wheel.replay").Find("ok")->yes && ds2::PlayerFit().WheelTutorial() == 3,
          "when tutorials are off no button promises a lesson or clears progress");
    bench.Ask("panel set tips_seen 0");
    Check(ds2::PlayerFit().WheelTutorial() == 0 && !ds2::PlayerFit().On(core::FitKey::TipsWhen),
          "resetting tutorials clears wheel progress without turning tips on");
}

void MenuDismissesTheGuide() {
    for (int ms : {100, 1200}) {
        Bench bench(false);
        const auto file = bench.folder / "fit.json";
        core::Fit fit;
        fit.Set(core::FitKey::TurnDegrees, 60);
        const auto original = fit.Json();
        Write(file, original);
        bench.Start();
        bench.panel->Welcome(core::UiLanguage::English);
        bench.Frames(400);
        Check(bench.open && Tab(bench) == "guide" && bench.Kept(file) == original, "seeing the guide alone does not dismiss it");
        Check(!bench.Menu(ms) && !bench.open, "Menu closes the automatic guide without pressing Start");
        auto saved = core::Fit::FromJson(bench.Kept(file));
        Check(saved && saved->Player().guided && saved->Get(core::FitKey::TurnDegrees) == 60,
              "dismissing the guide remembers it and keeps the player's turn angle");
        bench.Start();
        bench.panel->Welcome(core::UiLanguage::English);
        bench.Frames(400);
        Check(!bench.open, "the dismissed guide stays closed on the next launch");
    }
}

void KeepsAChosenLanguage() {
    Bench bench(false);
    Write(bench.folder / "fit.json", core::Fit().Json());
    bench.Start();
    bench.panel->Welcome(core::UiLanguage::Portuguese);
    Check(bench.Ask("panel").Find("language")->text == "en", "a player with a fit of their own keeps its language");
    bench.Frames(400);
    Check(bench.open, "and sees the guide once too");
}

bool KeepsExistingFit(bool busy) {
    Bench bench(false);
    const auto file = bench.folder / "fit.json";
    const std::string original = busy ? R"({"version":4,"turn_degrees":75})" : R"({"version":4,"turn_degrees":)";
    Write(file, original);
    HANDLE lock = INVALID_HANDLE_VALUE;
    if (busy) {
        lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Check(lock != INVALID_HANDLE_VALUE, "the fixture keeps the player's fit busy during the initial read");
    }
    bench.Start();
    if (busy) CloseHandle(lock);
    bench.panel->Welcome(core::UiLanguage::English);
    bench.Frames(400);
    Check(bench.open && Tab(bench) == "guide", "an unreadable fit does not prevent a player from seeing the guide");
    bench.hands.input.right.secondary = true;
    bench.Frames(3);
    Check(!bench.open, "the guide can be dismissed with defaults");
    const bool kept = bench.Kept(file) == original;
    bench.Ask("panel set turn_degrees 60");
    return kept && bench.Fit("turn_degrees") == 60 && bench.Kept(file) == original;
}

void WaitsForOptOut() {
    Bench bench(false);
    core::Fit fit;
    fit.Player().guided = true;
    Write(bench.folder / "fit.json", fit.Json());
    auto& issues = ds2::PlayerIssues();
    issues.Failed(true);
    bench.Start();
    bench.panel->Welcome(core::UiLanguage::English);
    bench.OpenIt();
    const auto version = issues.version.load();
    bench.Click("setting.3.less");
    Check(issues.version != version, "the player can ask to turn off recording after a write failure");
    Check(static_cast<unsigned>(issues.record.load()) != 0, "the panel must wait for confirmation before reporting recording off");
}

void ShowsCurrentPicture(core::UiLanguage language, int chosen) {
    Bench bench(false);
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Player().picture = chosen;
    const auto file = bench.folder / "fit.json";
    const auto original = fit.Json();
    Write(file, original);
    const bool pt = language == core::UiLanguage::Portuguese;
    const auto form = ds2::kPictureForms[chosen];
    ds2::ChoosePictureForm(form);
    bench.Start();
    bench.panel->Welcome(language);
    ds2::PictureNow now{.offered = true, .changing = true, .full = true, .drawn = 80};
    bench.panel->SetPicture(now);
    bench.OpenIt();
    const auto told = [&] {
        bench.panel->SetPicture(now);
        bench.Frame();
        return bench.Ask("panel").Find("form_told")->text;
    };
    const auto has = [](const std::string& line, const char* text) { return line.find(text) != std::string::npos; };
    const auto choice = chosen == 2 ? "Performance" : "Quality";
    const auto lesser = "Balanced";
    const auto warm = told();
    Check(has(warm, choice) && !has(warm, lesser), "starting is not a lasting fallback: " + warm);
    now.changing = false;
    const auto waiting = told();
    Check(has(waiting, choice) && has(waiting, lesser) && !has(waiting, pt ? "Reabra" : "Restart"),
          "temporary fallback keeps the choice and does not require a restart: " + waiting);
    now.room.refused = true;
    const auto refused = told();
    Check(has(refused, choice) && has(refused, lesser) && has(refused, pt ? "Reabra" : "Restart"),
          "only a session refusal suggests a restart: " + refused);
    if (chosen == 2) {
        // Same unavailable larger map as before. Only the outcome of the maker changes.
        now.room.build_failed = true;
        for (const bool changing : {false, true}) {
            now.changing = changing;
            const auto failed = told();
            Check(has(failed, choice) && has(failed, pt ? "One Eye falhou" : "One Eye failed") &&
                  has(failed, pt ? "2 vistas" : "2 views") && has(failed, pt ? "mais da GPU" : "GPU load") &&
                  !has(failed, lesser) && !has(failed, pt ? "Reabra" : "Restart"),
                  "a failed maker is distinct from a DLSS refusal or a wait for the first pair: " + failed);
        }
        now.room.build_failed = now.changing = false;
        Check(told() == refused, "the optional map still reports its own refusal");
    }
    now.full = now.room.refused = false;
    now.both = chosen == 2;
    if (now.both) {
        const auto both = told();
        Check(has(both, choice) && has(both, pt ? "dois olhos" : "both eyes") && !has(both, lesser),
              "both eyes alone are not proof of the crisper middle: " + both);
    }
    now.both = false;
    const auto back = told();
    Check(back == warm, "the original hint returns while the panel is still open: " + back);
    now.offered = false;
    const auto stereo = told();
    Check(has(stereo, choice) && has(stereo, pt ? "Estéreo" : "Stereo") && !has(stereo, lesser),
          "without the mod's frames the panel must not promise a sharper image: " + stereo);
    now.offered = true;
    now.card = 57;
    now.pairs = 30;
    Check(told() == back, "card telemetry does not change the selected text");
    Check(ds2::CurrentPictureForm() == form && bench.Kept(file) == original,
          "reporting the active image does not change the preference, scale or file");
    ds2::ChoosePictureForm(ds2::kFirstForm);
}

void LegacyFramesStayExternal(core::UiLanguage language, int saved) {
    Bench bench(false);
    const bool pt = language == core::UiLanguage::Portuguese;
    const auto file = bench.folder / "fit.json";
    const auto original = std::string(R"({"version":4,"first_steps":1,"player_picture":2,"player_frames":)") +
                          std::to_string(saved) + (pt ? R"(,"ui_language":1})" : "}");
    Write(file, original);
    ds2::UseOwnRenderScale(false);
    ds2::ChoosePictureForm(ds2::PictureForm::Sharp);
    bench.Start();
    bench.panel->Welcome(language);
    bench.panel->SetPicture(ds2::PictureNow{.drawn = 80});
    bench.OpenIt();
    const auto told = bench.Ask("panel").Find("form_told")->text;
    Check(told.find(pt ? "Nativo sem Framegen" : "Native without Framegen") != std::string::npos &&
              told.find("OFXR") == std::string::npos && told.find("DLSS-G") == std::string::npos && bench.Kept(file) == original,
          "old generators never silently become Native Framegen: " + told);
    bench.Click("setting.5.less");
    auto kept = core::Fit::FromJson(bench.Kept(file));
    Check(kept && kept->Player().frames == 0 && kept->Player().picture == 2 &&
              ds2::CurrentPictureForm() == ds2::PictureForm::Sharp, "saving Native Framegen leaves this session alone");
    bench.Click("setting.5.more");
    kept = core::Fit::FromJson(bench.Kept(file));
    Check(kept && kept->Player().frames == 1 && kept->Player().picture == 2, "there are only two choices");
}

void ExternalLayer(core::UiLanguage language) {
    Bench bench(false);
    const bool pt = language == core::UiLanguage::Portuguese;
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Set(core::FitKey::RenderScale, 85);
    fit.Player().quality = 3;
    fit.Player().frames = 1;
    const auto file = bench.folder / "fit.json";
    const auto original = fit.Json();
    Write(file, original);
    ds2::UseOwnRenderScale(false);
    bench.Start();
    bench.panel->Welcome(language);
    ds2::PictureNow now{.pairs = 30, .drawn = 85, .measured_px = {1520, 1512, 1712}};
    bench.panel->SetPicture(now);
    bench.OpenIt();
    const auto told = [&] { return bench.Ask("panel").Find("form_told")->text; };
    const auto plain = told();
    now.ofxr_loaded = true;
    bench.panel->SetPicture(now);
    const auto limited = told();
    Check(limited.find(pt ? " | Detalhe | " : " | Detail | ") != std::string::npos &&
              limited.find(pt ? "Máxima" : "Maximum") == std::string::npos,
          "the label follows a loaded layer even if the panel was already open: " + limited);
    bench.Click("setting.2.more");
    Check(bench.Kept(file) == original, "a capped output cannot silently replace the saved Maximum");
    Check(limited.find(pt ? "Com OFXR até 1792 x 2016" : "With OFXR up to 1792 x 2016") != std::string::npos &&
              limited.find("2048") == std::string::npos && limited.find("1520") != std::string::npos &&
              limited.find("1512") != std::string::npos && limited.find("F6") != std::string::npos,
          "a loaded layer caps Maximum without claiming generation or hiding the measured widths: " + limited);
    now.ofxr_loaded = false;
    bench.panel->SetPicture(now);
    Check(told() == plain && plain.find("2048 x 2304") != std::string::npos && bench.Kept(file) == original,
          "the layer alone changes the ceiling, never the preference");
    now.ofxr_loaded = true;
    bench.panel->SetPicture(now);
    bench.Click("setting.5.less");
    const auto request = told();
    Check(request.find("Disable") != std::string::npos && request.find("OFXR") != std::string::npos &&
              request.find(pt ? "Native Framegen ao reabrir" : "Native Framegen after restart") == std::string::npos,
          "a request for Native Framegen needs the external layer turned off: " + request);
    bench.Click("group.4");
    bench.Frames(47);
    const auto stats = bench.Ask("panel").Find("performance_told")->text;
    Check(stats.find(pt ? "OFXR carregado" : "OFXR loaded") != std::string::npos &&
              stats.find(pt ? "Nativo sem Framegen" : "Native without Framegen") != std::string::npos &&
              stats.find(pt ? "Pedido · Native Framegen" : "Requested · Native Framegen") != std::string::npos,
          "the actual mode, the loaded layer and the request remain distinct: " + stats);
}

void RatePreference(core::UiLanguage language) {
    Bench bench(false);
    const bool pt = language == core::UiLanguage::Portuguese;
    core::Fit fit;
    fit.SetLanguage(language);
    auto& saved = fit.Player();
    saved.guided = true;
    saved.quality = 3;
    saved.preferred_hz = 120;
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    const auto active = core::RefreshesPerPair(13'888'889);
    ds2::UseOwnRenderScale(true);
    ds2::ChoosePictureForm(ds2::PictureForm::Sharp);
    bench.Start();
    bench.panel->Welcome(language);
    const ds2::PictureNow picture{.offered = true, .pairs = 30, .drawn = 80};
    bench.panel->SetPicture(picture, 11'111'111);
    bench.OpenIt();
    const auto told = [&] { return bench.Ask("panel").Find("form_told")->text; };
    const auto kept = [&] {
        auto current = core::Fit::FromJson(bench.Kept(file));
        Check(current.has_value(), "saved picture is readable");
        return current->Player();
    };
    const auto read_only = [&] {
        return !bench.Ask("panel where setting.6.more").Find("ok")->yes &&
               !bench.Ask("panel where setting.6.less").Find("ok")->yes;
    };
    const auto period = [&](std::int64_t ns) {
        bench.panel->SetPicture(picture, ns);
        bench.Frame();
        return told();
    };
    const auto current = told();
    Check(current.find("OpenXR 90 Hz") != std::string::npos && current.find("120 Hz") == std::string::npos &&
              current.find("72 Hz") == std::string::npos && current.find("80 Hz") == std::string::npos && read_only(),
          "90 Hz shows the actual rate and no unrelated preferences: " + current);
    Check(bench.Kept(file) == fit.Json(), "viewing the effective output and rate does not write the profile");
    const auto standard = period(13'888'889);
    Check(standard.find(pt ? "Preferência para 72 Hz | Padrão" : "72 Hz preference | Standard") != std::string::npos &&
              standard.find(pt ? "36 pares/s × 2" : "36 pairs/s × 2") != std::string::npos &&
              standard.find("OpenXR 72 Hz") != std::string::npos && standard.find("90 Hz") == std::string::npos,
          "a change of OpenXR period alone enables the corresponding preference: " + standard);
    bench.Click("setting.6.more");
    const auto economy = told();
    auto expected = saved;
    expected.triple72 = true;
    Check(economy.find(pt ? "Preferência para 72 Hz | Economia" : "72 Hz preference | Economy") != std::string::npos &&
              economy.find(pt ? "Ao reabrir em 72 Hz · 24 pares/s × 3" : "At 72 Hz on restart · 24 pairs/s × 3") != std::string::npos &&
              economy.find("OpenXR 72 Hz") != std::string::npos && kept() == expected &&
              core::RefreshesPerPair(13'888'889) == active,
          "economy affects only the future 72 Hz preference: " + economy);
    const auto eighty = period(12'500'000);
    Check(eighty.find("OpenXR 80 Hz") != std::string::npos && eighty.find("72 Hz") == std::string::npos &&
              eighty.find(pt ? "26,7 pares/s × 3" : "26.7 pairs/s × 3") != std::string::npos,
          "80 Hz has its own standard pace: " + eighty);
    bench.Click("setting.6.more");
    expected.quad80 = true;
    const auto slower = told();
    Check(slower.find(pt ? "Preferência para 80 Hz | Economia" : "80 Hz preference | Economy") != std::string::npos &&
              slower.find(pt ? "Ao reabrir em 80 Hz · 20 pares/s × 4" : "At 80 Hz on restart · 20 pairs/s × 4") != std::string::npos &&
              kept() == expected && core::RefreshesPerPair(12'500'000) == 3,
          "80 Hz economy is saved independently for the next session: " + slower);
    Check(period(8'333'333).find("OpenXR 120 Hz") != std::string::npos && read_only(),
          "an ordinary 120 Hz reading has no economy buttons");
    const auto unknown = period(33'333'333);
    Check(unknown.find("OpenXR -- Hz") != std::string::npos && unknown.find("30 Hz") == std::string::npos &&
              read_only() && kept() == expected,
          "a game period cannot replace a headset reading or the saved preference");
    period(12'500'000);
    bench.Click("setting.5.more");
    expected.frames = 1;
    Check(read_only() && told().find("OpenXR 80 Hz") != std::string::npos &&
              told().find("2048 x 2304") != std::string::npos && kept() == expected,
          "native stereo reports Hz without offering pacing or erasing either choice");
    bench.Click("setting.5.less");
    Check(told().find(pt ? "Economia" : "Economy") != std::string::npos, "the preference comes back with Native Framegen");
    bench.Click("setting.6.less");
    expected.frames = 0;
    expected.quad80 = false;
    Check(kept() == expected && period(13'888'889) == economy, "restoring 80 Hz leaves 72 Hz untouched");
    bench.Click("setting.6.less");
    Check(kept() == saved && core::RefreshesPerPair(13'888'889) == active, "standard preserves the desktop hint and active pace");
}

void ImageControls(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    using enum core::FitKey;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Player().ultra = true;
    fit.Player().graphics[0] = 1;
    fit.Player().quad80 = true;
    fit.Player().vr_controller_compatibility = false;
    fit.Set(OwnRenderScale, 80);
    fit.Set(RenderScale, 85);
    fit.Set(SmoothTurn, 120);
    fit.Set(TurnDegrees, 60);
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    const auto startup = ds2vr::detail::ReadPlayerOptions(bench.folder);
    ds2::UseOwnRenderScale(true);
    ds2::ChoosePictureForm(ds2::PictureForm::Sharp);
    bench.Start();
    bench.panel->Welcome(language);
    ds2::PictureNow now{.offered = true, .drawn = 80, .drawn_px = {1432, 1616}};
    bench.panel->SetPicture(now);
    bench.OpenIt();
    const auto told = [&] { return bench.Ask("panel").Find("form_told")->text; };
    const auto first = told();
    for (const auto words : {"Native Framegen", "Balanced", "1792", "2016", "80 %", "1432", "1616"})
        Check(first.find(words) != std::string::npos, "profile, configured and measured resolution per eye: " + first);
    const bool pt = language == core::UiLanguage::Portuguese;
    Check(first.find(pt ? "Estimativa" : "Estimate") != std::string::npos, "an estimate must never be labelled as measured");
    now.measured_px = {1520, 1512, 1712};
    bench.panel->SetPicture(now);
    const auto measured = told();
    Check(measured.find("1520") != std::string::npos && measured.find("1512") != std::string::npos &&
              measured.find(pt ? "Medição" : "Measured") != std::string::npos && measured.find("1432") == std::string::npos,
          "resolution follows the last measured pair, including an unequal split: " + measured);
    // Detail is already at the ceiling. A disabled plus must not select a hidden Maximum.
    bench.Click("setting.2.more");
    Check(told().find("1792 x 2016") != std::string::npos, "Native Framegen limits Maximum to Detail");
    Check(bench.Kept(file) == fit.Json(), "the last visible size is also the last selectable size");
    bench.Click("setting.5.more");
    Check(told().find("1792 x 2016") != std::string::npos, "switching modes keeps the selected Detail");
    bench.Click("setting.2.more");
    const auto next = told();
    Check(next.find(pt ? " | Máxima | " : " | Maximum | ") != std::string::npos,
          "stereo without an external layer offers Maximum: " + next);
    Check(next.find(pt ? "Ao reabrir até 2048 x 2304" : "Next launch up to 2048 x 2304") != std::string::npos &&
          next.find(pt ? "E 1520 / D 1512 x 1712" : "L 1520 / R 1512 x 1712") != std::string::npos,
          "the stereo ceiling for the next launch must not replace either measured width: " + next);
    Check(next.find(pt ? "Native Framegen agora" : "Native Framegen now") != std::string::npos,
          "selecting stereo does not change the active generator: " + next);
    bench.Click("setting.5.less");
    const auto capped = told();
    auto capped_fit = core::Fit::FromJson(bench.Kept(file));
    Check(capped.find(pt ? " | Detalhe | " : " | Detail | ") != std::string::npos &&
              capped.find("1792 x 2016") != std::string::npos && capped.find("2048") == std::string::npos &&
              capped_fit && capped_fit->Player().quality == 3,
          "Native Framegen shows Detail and preserves the stereo preference: " + capped);
    bench.Click("setting.2.less");
    Check(told().find(pt ? " | Média | " : " | Medium | ") != std::string::npos &&
              told().find("1536 x 1728") != std::string::npos, "one minus starts at the effective size");
    bench.Click("setting.2.more");
    now.measured_px = {};
    bench.panel->SetPicture(now);
    Check(told() == first, "missing measurements restore the estimate");
    bench.Click("setting.1.more");
    Check(ds2::CurrentPictureForm() == ds2::PictureForm::Whole && told().find("Quality") != std::string::npos, "Quality selects two full eyes");
    bench.Click("setting.1.more");
    Check(ds2::CurrentPictureForm() == ds2::PictureForm::OneEye && told().find("Performance") != std::string::npos, "Performance selects One Eye");
    auto preferences = core::Fit::FromJson(bench.Kept(file));
    Check(preferences && preferences->Player().ultra && preferences->Player().graphics == fit.Player().graphics &&
              preferences->Player().quad80 && told().find("Ultra") != std::string::npos,
          "changing the picture preserves the saved Ultra graphics and 80 Hz pace");
    for (int i = 1; i <= 4; ++i) {
        bench.Click("own_render_scale_percent.more");
        Check(bench.Fit("render_scale_percent") == 80 + 5 * i, "each click raises this session's scale by five points");
    }
    bench.Click("setting.5.more");
    bench.Click("render_scale_percent.more");
    auto kept = core::Fit::FromJson(bench.Kept(file));
    Check(kept && kept->Get(RenderScale) == 90 && kept->Get(OwnRenderScale) == 100 && ds2::EyeScale() == 1.0f,
          "a scale saved for the next mode cannot resize the current session");
    bench.Click("setting.5.less");
    bench.Click("own_render_scale_percent.less");
    Check(bench.Fit("render_scale_percent") == 95, "the original scale is still selected on return");
    bench.Click("group.1");
    bench.Click("turn_mode.less");
    Check(bench.Fit("smooth_turn_dps") == 0 && bench.Fit("turn_degrees") == 60, "snap uses the angle already chosen");
    kept = core::Fit::FromJson(bench.Kept(file));
    Check(kept && kept->Get(SmoothTurn) == 0 && kept->Get(TurnDegrees) == 60, "snap replaces the existing file during play");
    bench.Click("turn_mode.more");
    Check(bench.Fit("smooth_turn_dps") == 120 && bench.Fit("turn_degrees") == 60, "return to continuous turning at the previous speed");
    kept = core::Fit::FromJson(bench.Kept(file));
    Check(startup == fit.Player() && kept && !kept->Player().vr_controller_compatibility &&
              kept->Get(SmoothTurn) == 120 && kept->Get(OwnRenderScale) == 95 &&
              kept->Get(RenderScale) == 90, "the loader keeps its options while the panel saves the new turn and both scales");
    ds2::UseOwnRenderScale(false);
    ds2::ChoosePictureForm(ds2::kFirstForm);
}

// A player can read the session in the menu without choosing another profile, starting a recording or saving anything.
void PerformancePage(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Player().picture = 2;
    const bool pt = language == core::UiLanguage::Portuguese;
    const auto file = bench.folder / "fit.json";
    const auto original = fit.Json();
    Write(file, original);
    ds2::ChoosePictureForm(ds2::PictureForm::OneEye);
    bench.Start();
    bench.panel->Welcome(language);
    ds2::PictureNow picture{.offered = true, .pairs = 29, .drawn = 80, .drawn_px = {1432, 1616}};
    bench.panel->SetPicture(picture);
    bench.OpenIt();
    const auto read = [&] {
        const auto report = bench.Ask("panel");
        const auto* status = report.Find("performance_told");
        return status ? status->text : std::string{};
    };
    const auto has = [](const std::string& line, const char* text) { return line.find(text) != std::string::npos; };
    Check(read().empty(), "no performance page on opening settings");
    Check(bench.Ask("panel where group.4").Find("ok")->yes, "a player has an optional performance page");
    bench.Click("group.4");
    const auto waiting = read();
    for (const auto word : {"29", "Native Framegen", "Performance", "80 %", "1432", "1616",
                            pt ? "Pares reais/s" : "Real pairs/s", pt ? "Estimativa" : "Estimate"})
        Check(has(waiting, word), "rate, session, requested profile and input estimate share one page: " + waiting);
    Check(!has(waiting, "90 Hz") && !has(waiting, pt ? "1 vista" : "1 view"),
          "a profile name does not prove a submitted view or a refresh rate: " + waiting);
    const auto sample = [&](std::int64_t period, unsigned views) {
        bench.panel->SetPicture(picture, period, views);
        bench.Frames(47);
        return read();
    };
    const auto single = sample(11'111'111, 1);
    Check(has(single, "90 Hz") && has(single, pt ? "1 vista" : "1 view") && has(single, "One Eye"),
          "the last one-view handoff is distinct from the refresh rate: " + single);
    Check(has(single, pt ? "sem ampliação" : "no enlargement") && !has(single, "Balanced"),
          "one eye at the player's output still identifies as Performance: " + single);
    picture.drawn = 100;
    picture.measured_single = {1792, 2016};
    const auto actual = sample(11'111'111, 1);
    Check(has(actual, pt ? "Medição · 1 vista 1792 x 2016" : "Measured · 1 view 1792 x 2016") &&
          has(actual, "100 %") && !has(actual, pt ? "Estimativa" : "Estimate") && !has(actual, "1432"),
          "the reconstructed eye does not have a second input: " + actual);
    picture.measured_single = {};
    picture.drawn = 80;
    const auto lost = sample(11'111'111, 1);
    Check(has(lost, pt ? "Estimativa" : "Estimate") && !has(lost, "1792"), "missing single input returns to the estimate");
    bench.panel->SetPicture(picture, 11'111'111, 1, true);
    bench.Frames(47);
    const auto enlarged = read();
    Check(has(enlarged, "Performance") && !has(enlarged, pt ? "sem ampliação" : "no enlargement"),
          "report when the optional larger map comes back: " + enlarged);
    bench.panel->SetPicture(picture, 8'333'333, 2);
    bench.Frame();
    Check(read() == enlarged, "avoid flickering numbers on adjacent frames");
    const auto both = sample(8'333'333, 2);
    Check(has(both, "120 Hz") && has(both, pt ? "2 vistas" : "2 views") && has(both, "Performance") &&
          has(both, pt ? "One Eye inativo" : "One Eye inactive") && !has(both, "Balanced"),
          "a stereo recovery is not a switch of profiles: " + both);
    picture.full = true;
    const auto waiting_room = sample(13'888'889, 2);
    Check(has(waiting_room, "72 Hz") && has(waiting_room, "Performance") && has(waiting_room, "Balanced"),
          "a known fallback names both profiles: " + waiting_room);
    picture.room.build_failed = picture.changing = true;
    const auto failed = sample(13'888'889, 2);
    Check(has(failed, "Performance") && has(failed, pt ? "One Eye falhou" : "One Eye failed") &&
          has(failed, pt ? "2 vistas" : "2 views") && has(failed, pt ? "mais da GPU" : "GPU load") &&
          has(failed, pt ? "Troque de perfil e volte" : "Switch profiles and back") && !has(failed, "Balanced"),
          "the profile is preserved while the player can see the added cost and how to retry: " + failed);
    const auto unknown = sample(13'888'889, 0);
    Check(has(unknown, pt ? "Sem leitura" : "No reading") && has(unknown, pt ? "One Eye falhou" : "One Eye failed"),
          "the warning is not evidence of a measured handoff: " + unknown);
    picture.room.build_failed = picture.changing = false;
    picture.full = false;
    picture.pairs = 0;
    const auto stale = sample(33'333'333, 1);
    Check(!has(stale, "30 Hz") && !has(stale, "72 Hz") && !has(stale, pt ? "1 vista" : "1 view"),
          "a bridge period and old handoff are not evidence of a running headset: " + stale);
    picture.pairs = 35;
    picture.offered = false;
    picture.measured_px = {1520, 1512, 1712};
    const auto direct = sample(11'111'111, 2);
    Check(has(direct, pt ? "Nativo sem Framegen" : "Native without Framegen") && has(direct, "Native Framegen")
          && has(direct, pt ? "Medição" : "Measured") && has(direct, "1520") && has(direct, "1512")
          && !has(direct, "1432") && !has(direct, "OFXR"),
          "current session, next start and true input dimensions stay separate: " + direct);
    bench.Click("group.0");
    Check(read().empty(), "the numbers stay within their own page");
    bench.Click("group.4");
    bench.hands.input.right.secondary = true;
    bench.Frame();
    bench.hands.input.right.secondary = false;
    bench.Frame();
    Check(!bench.open && read().empty() && bench.Kept(file) == original, "B closes the page without changing the file");
    ds2::ChoosePictureForm(ds2::kFirstForm);
}

void ClimbingControls(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    bench.Start();
    bench.panel->Welcome(language);
    bench.OpenIt();
    bench.Click("group.1");  // Comfort
    const auto visible = [&](const std::string& name) {
        const auto where = bench.Ask("panel where " + name);
        return where.Find("full") && where.Find("full")->yes;
    };
    for (int n = 0; n < 40 && !(visible("immersive_climbing.less") && visible("climb_with_both.more")); ++n) {
        bench.hands.input.right.stick_y = -1;
        bench.Frames(3);
        bench.hands.input.right.stick_y = 0;
        bench.Frames(3);
    }
    Check(visible("immersive_climbing.less") && visible("climb_with_both.more"), "Comfort offers the two climbing controls together");
    const auto ropes = ds2::FitWords(core::FitKey::ImmersiveClimbing, language).label;
    Check(ropes.find(language == core::UiLanguage::Portuguese ? "Cordas" : "Ropes") != std::string_view::npos,
          "the player can find ropes by name");
    Check(bench.Fit("immersive_climbing") == 1 && bench.Fit("climb_with_both") == 0, "hands on ropes by default, one hand on a ledge");
    bench.Click("immersive_climbing.less");
    Check(bench.Fit("immersive_climbing") == 0 && bench.Fit("climb_with_both") == 0, "rope movement is independent of ledge grip");
    bench.Click("climb_with_both.more");
    fit.Set(core::FitKey::ImmersiveClimbing, 0);
    fit.Set(core::FitKey::ClimbWithBoth, 1);
    bench.panel->Flush();
    Check(bench.Kept(file) == fit.Json(), "the existing climbing preferences keep their keys");
}

void FrameCounterSwitch(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Set(core::FitKey::CameraHeight, 12);
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    bench.Start();
    bench.panel->Welcome(language);
    bench.OpenIt();
    bench.Click("group.4");
    const auto where = bench.Ask("panel where fps_overlay.more");
    Check(where.Find("ok")->yes && where.Find("full")->yes, "Frame stats has a visible switch for the in-game FPS counter");
    Check(bench.Fit("fps_overlay") == 0, "the corner is free by default");
    bench.Click("fps_overlay.more");
    Check(bench.Fit("fps_overlay") == 1 && bench.Fit("camera_height_cm") == 12, "turn on the counter without changing the picture");
    bench.panel->Flush();
    bench.Start();
    bench.panel->Welcome(language);
    Check(bench.Fit("fps_overlay") == 1, "the requested counter survives reopening");
    bench.OpenIt();
    bench.Click("group.4");
    bench.Click("fps_overlay.less");
    bench.panel->Flush();
    Check(bench.Fit("fps_overlay") == 0 && bench.Kept(file) == fit.Json(), "the counter can be turned off during play");
}

// The launcher may have saved a profile for a different card. Enter the process-wide FSR route only for this last test.
void RadeonPages() {
    auto& selection = decima::fsr::selection;
    selection.PlayerGraphicsReady(true);
    Check(selection.Begin({.vendor = 0x1002, .adapter = 7, .hardware = true, .game = true,
                           .functions = true, .marker = true, .room = true, .headset = 7}), "fixture can select stereo FSR");
    ds2::ChoosePictureForm(ds2::PictureForm::Sharp);
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        const bool pt = language == core::UiLanguage::Portuguese;
        for (const auto frames : {0, 1}) {
            Bench bench(false);
            core::Fit fit;
            fit.SetLanguage(language);
            fit.Player().guided = true;
            fit.Player().frames = frames;
            fit.Player().picture = 2;
            fit.Player().quality = 3;
            const auto file = bench.folder / "fit.json";
            const auto original = fit.Json();
            Write(file, original);
            bench.Start();
            bench.panel->Welcome(language);
            bench.panel->SetPicture({.offered = !frames, .pairs = 30, .drawn = 80}, 11'111'111, 2);
            bench.OpenIt();
            const auto image = bench.Ask("panel").Find("form_told")->text;
            Check(image.find(pt ? " | Detalhe | " : " | Detail | ") != std::string::npos &&
                      image.find(pt ? "Máxima" : "Maximum") == std::string::npos,
                  "the FSR row shows the effective size in both modes: " + image);
            bench.Click("setting.2.more");
            Check(bench.Kept(file) == original && !bench.Ask("panel where own_render_scale_percent.more").Find("ok")->yes &&
                      !bench.Ask("panel where render_scale_percent.more").Find("ok")->yes, "fixed FSR cannot change the saved scales");
            Check(image.find("AMD FSR") != std::string::npos && image.find("1792 x 2016") != std::string::npos, "FSR caps both modes at Detail: " + image);
            if (frames) {
                ds2::PictureNow external{.pairs = 30, .drawn = 80, .ofxr_loaded = true};
                bench.panel->SetPicture(external, 11'111'111, 2);
                const auto status = bench.Ask("panel").Find("form_told")->text;
                Check(status.find("AMD FSR") != std::string::npos && status.find("OFXR") != std::string::npos &&
                      status.find("F6") != std::string::npos && status.find("Disable") == std::string::npos,
                      "stereo FSR can use an external generator: " + status);
                external.ofxr_loaded = false;
                bench.panel->SetPicture(external, 11'111'111, 2);
                Check(bench.Ask("panel").Find("form_told")->text == image, "restore the stereo hint without a layer");
                external.ofxr_loaded = true;
                bench.panel->SetPicture(external, 11'111'111, 2);
            }
            bench.Click("group.4");
            bench.Frames(47);
            const auto stats = bench.Ask("panel").Find("performance_told")->text;
            Check(stats.find("AMD FSR") != std::string::npos && stats.find(pt ? "2 vistas" : "2 views") != std::string::npos && stats.find("80 %") != std::string::npos &&
                  stats.find("Performance") == std::string::npos && stats.find("Balanced") == std::string::npos && stats.find("One Eye") == std::string::npos,
                  "FSR stereo does not borrow the other card's image profile: " + stats);
            if (frames) Check(stats.find("OFXR") != std::string::npos && stats.find("F6") != std::string::npos,
                              "report a loaded layer without claiming it generated frames: " + stats);
            Check(bench.Kept(file) == original, "displaying the FSR route preserves the other card's choices");
        }
    }
}

void FollowTheFirstSteps(core::UiLanguage language) {
    const bool pt = language == core::UiLanguage::Portuguese;
    std::string guide;
    for (const auto& row : ds2::GuideWords(language)) {
        guide.append(row.world).append(" ").append(row.menu).append("\n");
    }
    const auto has = [&](std::string_view text) { return guide.find(text) != std::string::npos; };
    Check(has(pt ? "Conforto" : "Comfort") && !has(pt ? "Básico" : "Basic") &&
              has(ds2::FitWords(core::FitKey::CameraHeight, language).label), "walking height is in Comfort");
    Check(has(pt ? "gatilho direito" : "right trigger") && has(pt ? "Ajustes" : "Settings") &&
              has(pt ? "Centralizar" : "Recenter") && has(" B"), "the guide explains how to choose and close");
    Check(has(pt ? "quarto" : "room") && has(pt ? "cena" : "cutscene") && has("1 s"),
          "the left Menu button has different rules in the room, in menus and during cutscenes");
    Check(has("D-pad") && has(pt ? "orelha" : "ear") && has(pt ? "analógico" : "stick") &&
          has(pt ? "sem apertar o Grip" : "without pressing Grip"),
          "the first-run guide explains the D-pad fallback in both languages");

    Bench bench;
    bench.panel->Welcome(language);
    bench.Frames(400);
    Check(bench.open && Tab(bench) == "guide", "a new player sees the guide");
    bench.Click("tab.settings");
    const auto centre = bench.Ask("panel where recenter");
    Check(centre.Find("ok")->yes && centre.Find("full")->yes, "the entire Recenter button is visible");
    bench.Click("recenter");
    const auto request = bench.panel->PendingRecenter();
    Check(request.has_value(), "the right trigger requests a new centre");
    bench.panel->RecenterResult({request->id, true});
    const auto status = bench.Ask("panel").Find("recenter_note")->text;
    Check(status == (pt ? "Centralizado" : "Recentered") && has(status), "wait for the status named in the guide");
    bench.Click("group.1");
    const auto height = bench.Ask("panel where camera_height_cm.more");
    Check(height.Find("ok")->yes && height.Find("full")->yes, "Comfort shows walking height without scrolling");
    bench.hands.input.right.secondary = true;
    bench.Frames(3);
    Check(!bench.open && !bench.game.input.right.secondary, "B closes the panel without acting in the game");
}

void SaysTheSameInBothLanguages() {
    const auto english = ds2::GuideWords(core::UiLanguage::English), portuguese = ds2::GuideWords(core::UiLanguage::Portuguese);
    Check(english.size() == portuguese.size() && !english.empty(), "the guide has the same rows in both languages");
    for (std::size_t i = 0; i < english.size(); ++i) {
        Check(english[i].world.empty() == portuguese[i].world.empty() && english[i].menu.empty() == portuguese[i].menu.empty() &&
                  english[i].control != portuguese[i].control, "row " + std::to_string(i) + " is the same kind of row, translated");
    }
}

}  // namespace

int main() {
    OpensByItselfOnce();
    MenuDismissesTheGuide();
    KeepsAChosenLanguage();
    const bool malformed = KeepsExistingFit(false), busy = KeepsExistingFit(true);
    Check(malformed && busy, "a player's unreadable fit survives the guide and in-session changes");
    SaysTheSameInBothLanguages();
    WaitsForOptOut();
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese})
        for (const auto choice : {1, 2}) ShowsCurrentPicture(language, choice);
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        FollowTheFirstSteps(language);
        WheelLesson(language);
        ExternalLayer(language);
        RatePreference(language);
        ImageControls(language);
        PerformancePage(language);
        FrameCounterSwitch(language);
        ClimbingControls(language);
        for (const auto saved : {1, 2, 3}) LegacyFramesStayExternal(language, saved);
    }
    RadeonPages();
    std::puts("panel: the first steps");
    return 0;
}
