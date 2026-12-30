#include "ds2/panel_copy.h"
#include "panel_bench.h"

#include "core/control_art.h"
#include "core/gesture_art.h"

namespace {
using namespace panel_test;
using core::FitKey;

void MenuInstructions(core::UiLanguage language) {
    const bool pt = language == core::UiLanguage::Portuguese;
    std::string guide;
    for (const auto& row : ds2::GuideWords(language)) {
        guide.append(row.world).append(" ").append(row.menu).append("\n");
    }
    const auto has = [&](std::string_view text) { return guide.find(text) != std::string::npos; };
    Check(has(pt ? "mão baixa" : "hand down") && has(pt ? "analógico esquerdo" : "left stick") &&
              has(pt ? "A no controle direito" : "A on the right controller"),
          "the first-run guide explains how to move and confirm in the main menu");
    Check(has(pt ? "fechar o Guia" : "close the Guide") && has(pt ? "Início" : "Home") &&
              has(pt ? "Compatibilidade dos controles VR" : "VR Controller Compatibility") &&
              has(pt ? "reabra o jogo" : "restart the game"),
          "the guide names the Player setting to try if the menu still ignores input");
    Check(has(pt ? "Menu no controle esquerdo" : "Menu on the left controller"), "the default guide names the left Menu button");
    for (const auto binding : {core::MenuButton::LeftStick, core::MenuButton::RightStick}) {
        const bool left = binding == core::MenuButton::LeftStick;
        const auto button = left ? "L3" : "R3";
        const auto click = left ? "LeftClick" : "RightClick";
        guide.clear();
        for (const auto& row : ds2::GuideWords(language, binding)) guide.append(row.world);
        Check(has(button) && !has(pt ? "Menu no controle esquerdo" : "Menu on the left controller"),
              "the guide identifies the selected stick click instead of the original Menu button");
        for (const auto& original : core::VrControls()) {
            const auto row = ds2::ControlWords(original, language, binding);
            const auto pictures = ds2::ControlPictures(original.control, binding);
            if (original.control == "Coffin board") {
                Check(row.world.find("Experimental") != std::string_view::npos, "lean steering remains in the board guide after a button swap");
                Check(left || row.world.find("Menu") != std::string_view::npos, "moving Menu to R3 moves the board jump to Menu");
            }
            if (original.control.starts_with("Menu button"))
                Check(row.control.starts_with(button) && !pictures.empty() && pictures.front() == click,
                      "both Menu presses show the selected button and drawing");
            if (original.control == (left ? "Left stick" : "Right stick"))
                Check(row.world.find("Menu") != std::string_view::npos, "the selected stick explains the displaced action");
            if (original.control == "Take a vehicle apart")
                Check(row.world.find(left ? "R3" : "L3") != std::string_view::npos && pictures.size() == 2 &&
                          pictures.front() == "Menu" && pictures.back() == (left ? "RightClick" : "LeftClick"),
                      "vehicle dismantling uses the physical Menu button and the other stick");
        }
    }
}

void MappedInstructions(core::UiLanguage language) {
    const bool pt = language == core::UiLanguage::Portuguese;
    core::Fit fit;
    fit.SetLanguage(language);
    auto& map = fit.Player().controls;
    map = {1, {13, 5, 2, 6, 0, 1, 3, 10, 9, 7, 8, 12, 11}};
    Check(map.Valid(), "the custom Index fixture is a valid full configuration");
    std::string guide;
    for (const auto& row : ds2::PlayerGuide(fit)) guide += row.world + " " + row.menu + "\n";
    for (const char* key : pt ? std::array{"trackpad direito", "B esquerdo", "trackpad esquerdo", "Grip esquerdo", "analógico direito"} :
                                std::array{"right trackpad", "left B", "left trackpad", "left Grip", "right stick"})
        Check(guide.find(key) != guide.npos, std::string("the guide names the physical input ") + key);
    Check(guide.find(pt ? "Confirme com A no controle direito" : "press A on the right controller") == guide.npos,
          "the initial instructions cannot recommend a conflicting default");
    bool pickup = false;
    for (const auto& original : core::VrControls()) {
        const auto row = ds2::ControllerEntry(original, fit);
        for (const auto& icon : row.pictures) Check(!core::ArtNamed(icon).empty(), "the remapped drawing is available to the Player");
        if (original.control == "Left Y")
            Check(row.wheel && row.control == (pt ? "A direito" : "right A") && row.pictures.front() == "IndexRightA",
                  "the weapon button is still searchable as part of the wheel");
        if (original.control == "Pod on the chest")
            Check(row.pictures == std::vector<std::string_view>{"Pod", "LeftTrigger", "RightTrigger"} &&
                      row.world.find(pt ? "umbigo" : "belly button") != row.world.npos &&
                      row.world.find(pt ? "gatilho esquerdo" : "left trigger") != row.world.npos &&
                      row.world.find(pt ? "gatilho direito" : "right trigger") != row.world.npos,
                  "the pod guide gives the starting height and both remapped inputs");
        if (original.control == "Take a vehicle apart")
            Check(row.pictures.size() == 2 && row.pictures.front() == "IndexLeftA" && row.pictures.back() == "RightClick" &&
                      row.world.find(pt ? "A esquerdo" : "left A") != row.world.npos && row.world.find("R3") != row.world.npos,
                  "the guide displays the exact custom pair for dismantling");
        if (original.control == "Menu button, short press")
            Check(row.pictures.front() == "RightPad" && row.control.starts_with(pt ? "trackpad direito" : "right trackpad"),
                  "Menu can use the additional right trackpad");
        if (original.control == "Left stick")
            Check(row.pictures.front() == "RightUp" && row.control == (pt ? "analógico direito" : "right stick"),
                  "movement follows its axis, not its click");
        if (original.control == "Coffin board")
            Check(row.world.find(pt ? "analógico direito" : "right stick") != row.world.npos &&
                      row.world.find("Experimental") != row.world.npos && row.world.find("R3") != row.world.npos,
                  "the board keeps lean steering alongside the remapped stick and jump");
        if (original.control == "Reload") {
            auto physical = fit;
            physical.Set(FitKey::PhysicalReload, 1);
            physical.Set(FitKey::AutoReload, 0);
            const auto text = ds2::ControllerEntry(original, physical).world;
            Check(text.find(pt ? "até encaixar" : "until it clicks") != text.npos &&
                      text.find(pt ? "trackpad esquerdo" : "left trackpad") != text.npos &&
                      text.find(pt ? "gatilho esquerdo" : "left trigger") != text.npos,
                  "physical insertion explains when to release and keeps both mapped inputs");
            physical.Set(FitKey::AutoReload, 1);
            Check(ds2::ControllerEntry(original, physical).world == row.world, "automatic reload ignores the physical preference");
        }
        if (original.control == "Cargo on the board")
            pickup = row.pictures == std::vector<std::string_view>{"LeftTrigger", "RightTrigger", "IndexLeftB"} &&
                     row.world.find(pt ? "gatilho esquerdo" : "left trigger") != row.world.npos &&
                     row.world.find(pt ? "gatilho direito" : "right trigger") != row.world.npos &&
                     row.world.find(pt ? "B esquerdo" : "left B") != row.world.npos;
        if (original.control == "Vehicle visor")
            Check(row.world.find(pt ? "gatilho esquerdo" : "left trigger") != row.world.npos && row.world.find("L3") != row.world.npos,
                  "the vehicle visor shows the selected grip and mark inputs");
    }
    Check(pickup, "board pickup names both mapped grips and the button alternative");
    render::PanelUi ui;
    ui.SetLanguage(language);
    ui.InteractionGuide(render::Interaction::Terminal);
    const auto before = ui.picture();
    ui.SetControls(map);
    ui.InteractionGuide(render::Interaction::Terminal);
    Check(ui.picture() != before, "changing the physical interaction button invalidates the cached prompt");
}

void LanguageSetting() {
    Bench bench;
    bench.OpenIt();
    // The three posture heights share one visible row. Language follows the visible settings.
    bench.hands.pose.right.aim.tracked = false;
    const auto push = [&](float x, float y) {
        bench.hands.input.right.stick_x = x;
        bench.hands.input.right.stick_y = y;
        bench.Frames(3);
        bench.hands.input.right.stick_x = bench.hands.input.right.stick_y = 0;
        bench.Frames(3);
    };
    push(1, 0);
    for (std::size_t i = 0; i < static_cast<std::size_t>(FitKey::Count); ++i) push(0, -1);
    bench.hands.pose.right.aim.tracked = true;
    bench.Click("language.more");
    const auto settings = bench.Ask("panel");
    Check(settings.Find("language")->text == "pt-BR" && ds2::PlayerFit().language() == core::UiLanguage::Portuguese,
          "using the language row of the VR menu updates the shared preference");
    const auto saved = core::Fit::FromJson(bench.Kept(bench.folder / "fit.json"));
    Check(saved && saved->language() == core::UiLanguage::Portuguese, "the selected language survives saving and reopening");
    bench.Click("language.less");
    Check(bench.Ask("panel").Find("language")->text == "en", "the same row restores English");
}

void LadderPlacement(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    fit.Player().guided = true;
    fit.SetLanguage(language);
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    bench.Start();
    bench.panel->Welcome(language);
    bench.OpenIt();
    Check(bench.Ask("panel where group.5").Find("ok")->yes, "Experimental is reachable below Frame stats");
    bench.Click("group.5");
    const auto where = bench.Ask("panel where ladder_placement.more");
    Check(where.Find("ok")->yes && where.Find("full")->yes, "Ladder placement fits the Experimental page");
    Check(bench.Fit("ladder_placement") == 0, "existing players keep immersive placement");
    const auto weight = bench.Ask("panel where aim_weight.more");
    Check(weight.Find("ok")->yes && weight.Find("full")->yes, "aim damping fits below ladder placement");
    Check(bench.Fit("aim_weight") == 0, "direct aim by default");
    const auto board = bench.Ask("panel where board_lean.more");
    Check(board.Find("ok")->yes && board.Find("full")->yes, "board steering fits on the Experimental page");
    Check(bench.Fit("board_lean") == 0, "the stick steers the board by default");
    bench.Click("board_lean.more");
    bench.Click("aim_weight.more");
    bench.Click("ladder_placement.more");
    Check(bench.Fit("ladder_placement") == 1, "select stabilized placement");
    bench.Click("ladder_placement.more");
    bench.panel->Flush();
    bench.Start();
    bench.panel->Welcome(language);
    Check(bench.Fit("ladder_placement") == 2 && bench.Fit("immersive_climbing") == 1, "head aiming survives reopening independently of climbing");
    Check(bench.Fit("aim_weight") == 1, "light damping survives a restart");
    Check(bench.Fit("board_lean") == 1, "lean steering survives a restart");
    bench.OpenIt();
    bench.Click("group.5");
    bench.Click("ladder_placement.less");
    bench.Click("ladder_placement.less");
    bench.Click("aim_weight.less");
    bench.Click("board_lean.less");
    bench.panel->Flush();
    Check(bench.Kept(file) == fit.Json(), "going back to immersive restores the original preferences");
}

void VehicleVisor(core::UiLanguage language) {
    Bench bench(false);
    core::Fit fit;
    fit.Player().guided = true;
    fit.SetLanguage(language);
    fit.Set(FitKey::TruckSeat, 5);
    const auto file = bench.folder / "fit.json";
    Write(file, fit.Json());
    const auto open = [&] {
        bench.Start();
        bench.panel->Welcome(language);
        bench.OpenIt();
        bench.Click("group.1");  // Comfort
        for (int n = 0; n < 40; ++n) {
            const auto where = bench.Ask("panel where vehicle_visor.less");
            if (where.Find("full") && where.Find("full")->yes) return;
            bench.hands.input.right.stick_y = -1;
            bench.Frames(3);
            bench.hands.input.right.stick_y = 0;
            bench.Frames(3);
        }
        Check(false, "the vehicle visor is reachable in Comfort");
    };
    open();
    Check(bench.Fit("vehicle_visor") == 1, "an older profile gets the on-foot visor on every ride");
    bench.Click("vehicle_visor.less");
    Check(!ds2::PlayerFit().On(FitKey::VehicleVisor), "compact takes effect during play");
    bench.panel->Flush();
    open();
    Check(bench.Fit("vehicle_visor") == 0, "compact survives reopening");
    bench.Click("vehicle_visor.more");
    bench.panel->Flush();
    Check(bench.Kept(file) == fit.Json(), "switching back to full preserves the seat and other settings");
}

void Notices() {
    Bench bench;
    bench.OpenIt();
    Check(ds2::PlayerFit().Get(FitKey::GameNotices) == 2, "every notice shows until he asks for fewer");
    bench.Click("group.3");  // with the picture and the subtitles
    bench.Click("game_notices.less");
    Check(ds2::PlayerFit().Get(FitKey::GameNotices) == 1 && bench.Fit("game_notices") == 1, "a click leaves the ones that matter");
    bench.Click("game_notices.less");
    Check(ds2::PlayerFit().Get(FitKey::GameNotices) == 0, "and another none");
}

// How a scene of the game is seen: in the window from the start, and flat by no choice of his.
void Scenes() {
    Bench bench;
    Write(bench.folder / "fit.json", R"({"version": 4, "scene_way": 1})");
    bench.Start();
    bench.OpenIt();
    Check(ds2::PlayerFit().Get(FitKey::SceneWay) == 1, "a scene is in the window from the start");
    Check(bench.Ask("panel where room_first_person.more").Find("ok")->yes, "the row over it is in sight");
    Check(bench.Ask("panel where scene_way.more").Find("ok")->yes == core::kScenesInDepth, "the choice has a row only where a scene can have depth");
    if (!core::kScenesInDepth) return;
    bench.Click("scene_way.more");
    Check(ds2::PlayerFit().Get(FitKey::SceneWay) == 2 && bench.Fit("scene_way") == 2, "a click puts it all around him, at once");
    bench.Click("scene_way.less");
    Check(ds2::PlayerFit().Get(FitKey::SceneWay) == 1, "and back");
}

// The tips of the tutorial: a row for when they come, one for their size, and a button that starts them again once a gesture has worked.
void Tips() {
    Bench bench;
    bench.OpenIt();
    core::TipMemory learned;
    learned.Note(5, 20813);
    bench.panel->NoteTips(learned);
    Check(ds2::PlayerFit().tips() == learned && ds2::PlayerFit().Get(FitKey::TipsSeen) == 2, "a gesture that worked is known at once");
    const auto kept = core::Fit::FromJson(bench.Kept(bench.folder / "fit.json"));
    Check(kept && kept->tips() == learned, "and in the next session");
    // The three rows are the last of the first group, below what the page shows at first: the stick goes down to them. It passes over the
    // last one while there is nothing to start again.
    auto& right = bench.hands.input.right;
    bench.hands.pose.right.aim.tracked = false;
    for (int push = 0; push < 10; ++push) {
        (push ? right.stick_y : right.stick_x) = push ? -1.f : 1.f;
        bench.Frames(3);
        right.stick_x = right.stick_y = 0;
        bench.Frames(3);
    }
    bench.hands.pose.right.aim.tracked = true;
    Check(ds2::PlayerFit().Get(FitKey::TipsWhen) == 1, "the tips come until he has learned them");
    bench.Click("tips_when.less");
    Check(!ds2::PlayerFit().On(FitKey::TipsWhen) && bench.Fit("tips_when") == 0, "a click turns the tutorial off");
    bench.Click("tips_when.more"), bench.Click("tips_when.more");
    Check(ds2::PlayerFit().Get(FitKey::TipsWhen) == 2, "and two more show every tip each time");
    bench.Click("tips.more");
    Check(ds2::PlayerFit().Get(FitKey::Tips) == 2 && ds2::PlayerFit().tips() == learned, "their size is a row of its own");
    Check(!bench.Ask("panel where tips_seen.less").Find("ok")->yes, "starting again is one button");
    bench.Click("tips_seen.more");
    Check(ds2::PlayerFit().tips() == core::TipMemory{} && bench.Fit("tips_seen") == 0, "the button starts them all again");
    bench.Click("tips_seen.more");
    Check(ds2::PlayerFit().Get(FitKey::TipsSeen) == 0, "and does nothing with nothing to start again");
}

void TranslatedChecklist() {
    Bench bench;
    const auto original = bench.folder / "checklist.json";
    Write(original, kList);
    bench.Start();
    const auto path = bench.folder / "temporary checklist" / "checklist.json";
    Write(path, R"({"title":"Wrist","title_pt_br":"Pulso","items":[{"id":"breath","text":"Check breath.","text_pt_br":"Confira o fôlego.","mark":"ok"}]})");
    const auto load = "panel list temporary \"" + path.string() + "\"";
    Check(bench.Ask(load).Find("ok")->yes, "the temporary bilingual checklist loads");
    Check(!bench.Ask(load).Find("ok")->yes, "a second temporary checklist cannot replace the saved previous one");
    bench.Ask("panel set ui_language 1");
    const auto portuguese = bench.Ask("panel");
    Check(portuguese.Find("list")->Find("title")->text == "Pulso", "the loaded checklist title follows the VR language");
    Check(portuguese.Find("list")->Find("marked")->number == 1, "the same mark is kept after changing the language");
    bench.OpenIt();
    bench.Click("tab.run");
    bench.Click("check.0.not_ok");
    std::string why;
    const auto list = core::ReadChecklist(bench.Kept(path), why);
    Check(list && list->items[0].mark == core::Mark::NotOk &&
          list->items[0].Text(core::UiLanguage::Portuguese) == "Confira o fôlego.",
          "the native file writer keeps the new mark and the translated item");
    bench.Ask("panel set ui_language 0");
    Check(bench.Ask("panel").Find("list")->Find("title")->text == "Wrist", "the English title returns");
    Check(bench.Ask("panel list restore").Find("ok")->yes && bench.Kept(original) == kList &&
          bench.Ask("panel").Find("list")->Find("title")->text == "Try it",
          "restoring the previous checklist leaves its original file intact");
}

// What a row says to do and what should come of it, in his language, and its drawings by name.
void ExplainedChecklist() {
    Bench bench(false);
    std::string words;
    while (words.size() < 170) words += "Feche a m\xC3\xA3o e soque. ";
    Write(bench.folder / "checklist.json", R"({"title": "Try it", "items": [{"id": "punch", "text": "Punch", "mark": null, "do": "Punch.", "see": "It hits.",)"
          R"( "art": ["Punch", "NoSuchDrawing"], "do_pt_br": ")" + words + R"(", "see_pt_br": ")" + words + R"("}, {"id": "walk", "text": "Walk", "mark": null}]})");
    bench.Start();
    bench.OpenIt();
    bench.Click("tab.run");
    const auto high = [&](const char* row) { return (*bench.panel->ui().Rect(row))[3]; };
    const float english = high("check.0");
    Check(english > high("check.1") + 40, "a drawing has its room over the buttons, and a name that is none is left out");
    bench.Ask("panel set ui_language 1");
    bench.Frames(5);
    Check(high("check.0") > english + 40, "in Portuguese its own words stand there, which are longer here");
}

void RehearsalPicker() {
    Bench bench;
    const auto original = bench.folder / "checklist.json";
    Write(original, kList);
    bench.Start();
    const auto root = bench.folder / "launcher-rehearsals";
    const auto catalog = root / "catalog.json";
    const auto wrist = root / "wrist/1/checklist.json";
    const auto image = root / "clarity/1/checklist.json";
    Write(wrist, R"({"title":"Wrist","title_pt_br":"Pulso","items":[{"id":"one","text":"Monitor","text_pt_br":"Monitor","mark":null}]})");
    Write(image, R"({"title":"Image","title_pt_br":"Imagem","items":[{"id":"one","text":"Horizon","text_pt_br":"Horizonte","mark":null}]})");
    const auto load = "panel list rehearsals \"" + catalog.string() + "\"";
    Write(catalog, R"({"selected":"wrist","plans":[{"id":"../","revision":1}]})");
    Check(!bench.Ask(load).Find("ok")->yes, "a rehearsal index cannot refer to arbitrary files");
    auto index = std::string(R"({"selected":"wrist","plans":[{"id":"wrist","revision":1},{"id":"clarity","revision":1})");
    for (unsigned i = 0; i < 12; ++i) {
        const auto id = "plan-" + std::to_string(i);
        Write(root / id / "1/checklist.json", kList);
        index += ",{\"id\":\"" + id + "\",\"revision\":1}";
    }
    Write(catalog, index + "]}");
    Check(bench.Ask(load).Find("ok")->yes, "a catalog of ready rehearsals can be loaded for the visor");
    bench.OpenIt();
    bench.Click("tab.run");
    bench.Click("check.0.ok");
    bench.Click("rehearsals.toggle");
    bench.Click("rehearsal.2");
    Check(bench.Ask("panel").Find("list")->Find("title")->text == "Image", "the visor picker loads a different ready rehearsal");
    bench.Ask("panel set ui_language 1");
    bench.Click("rehearsals.toggle");
    bench.Click("rehearsal.1");
    const auto again = bench.Ask("panel");
    Check(again.Find("list")->Find("title")->text == "Pulso" && again.Find("list")->Find("marked")->number == 1,
          "returning to a rehearsal retains the shared mark and uses the current VR language");
    bench.Click("rehearsals.toggle");
    bench.Click("rehearsal.0");
    Check(bench.Ask("panel").Find("list")->Find("title")->text == "Try it" && bench.Kept(original) == kList,
          "the original checklist remains accessible with its original file and marks");
    bench.Click("rehearsals.toggle");
    Check(!bench.Ask("panel where rehearsal.14").Find("ok")->yes, "the final rehearsal starts below the viewport");
    bench.hands.pose.right.aim.tracked = false;
    for (int i = 0; i < 16; ++i) {
        bench.hands.input.right.stick_y = -1;
        bench.Frames(3);
        bench.hands.input.right.stick_y = 0;
        bench.Frames(3);
    }
    bench.hands.pose.right.aim.tracked = true;
    const auto last = bench.Ask("panel where rehearsal.14");
    const auto toggle = bench.Ask("panel where rehearsals.toggle");
    Check(last.Find("full") && last.Find("full")->yes && toggle.Find("full") && toggle.Find("full")->yes,
          "the stick reaches the last ready rehearsal and the picker control stays in the header");
    bench.Click("rehearsal.14");
    Check(bench.Ask("panel").Find("rehearsal")->Find("id")->text == "plan-11", "the last rehearsal is selectable");
}

void ScrollTo(Bench& bench, const std::string& name) {
    const auto full = [&] {
        const auto where = bench.Ask("panel where " + name);
        return where.Find("full") && where.Find("full")->yes;
    };
    for (int tries = 0; tries < 64 && !full(); ++tries) {
        bench.hands.input.right.stick_y = -1;
        bench.Frames(3);
        bench.hands.input.right.stick_y = 0;
        bench.Frames(3);
    }
    Check(full(), "the real catalog control can scroll fully into view: " + name);
}

void OpeningMarks(const std::string& id, const std::string& other) {
    Bench bench(false);
    const auto home = bench.folder / "launcher-rehearsals";
    const auto path = home / ("catalog-" + id + ".json");
    const auto review = home / id / "3/checklist.json";
    const auto ordinary = bench.folder / "checklist.json";
    Write(ordinary, kList);
    Write(home / "wrist/1/checklist.json", kList);
    Write(home / other / "3/checklist.json", kList);
    Write(path, "{\"selected\":\"" + id + "\",\"plans\":[{\"id\":\"" + id + "\",\"revision\":3},"
                "{\"id\":\"wrist\",\"revision\":1},{\"id\":\"" + other + "\",\"revision\":3}]}");
    Write(review, R"({"title":"Changes","title_pt_br":"Mudancas","items":[)"
                  R"({"id":"walk","text":"Repair a worn container","text_pt_br":"Reparo da embalagem","do":"Find a carried container below 100%. Note its condition. Hold right Grip, aim the spray at your torso, then pull the right trigger briefly.","do_pt_br":"Com uma caixa no corpo, confira se a embalagem est\u00e1 abaixo de 100%. Anote o valor. Segure o Grip direito, mire no tronco e aperte brevemente o gatilho direito.",)"
                  R"("see":"The same container improves. Check the container value separately from the contents or the spray level. Leave unmarked if you have no worn container.","see_pt_br":"A condi\u00e7\u00e3o da mesma embalagem melhora. Confira o valor da caixa em separado do conte\u00fado e do n\u00edvel do spray. Sem caixa gasta, deixe sem marca.","mark":"ok"}]})");
    const auto open = [&] {
        std::string why;
        auto catalog = ds2::ReadRehearsalCatalog(path, why);
        Check(catalog.has_value(), "a private review catalog loads");
        bench.panel = std::make_unique<ds2::Panel>(bench.folder, ds2::Panel::Log{}, ds2::FileSaver::Write{}, std::move(catalog));
        bench.OpenIt();
        bench.Click("tab.run");
    };
    const auto marks = [&] {
        const auto reply = bench.Ask("panel");
        const auto* plan = reply.Find("rehearsal");
        Check(plan && plan->Find("revision") && plan->Find("revision")->number == 3, "the original review revision");
        const auto* times = plan->Find("opening_marks");
        Check(times && times->IsArray(), id + " distinguishes this opening from saved marks");
        return times->items;
    };
    const auto in_view = [&] {
        bench.Frames(5);
        for (const auto* name : {"check.0", "check.0.ok", "check.0.not_ok"})
            Check(bench.panel->ui().FullyVisible(name), "the selected row and both verdict buttons fit in the headset");
        return bench.panel->ui().Rect("check.0.ok");
    };
    open();
    Check(marks().empty(), "a saved OK was not marked during this opening");
    const auto english = in_view();
    bench.Click("check.0.not_ok");
    const auto failed = marks();
    Check(failed.size() == 1 && failed[0].Find("id")->text == "walk" && failed[0].Find("mark")->text == "not ok",
          "the actual click is linked to the item ID and mark");
    const auto when = failed[0].Find("at")->text;
    Check(when.size() == 8 && when[2] == ':' && when[5] == ':' && in_view() == english,
          "a local time with seconds fits without moving the buttons");
    bench.Ask("panel set ui_language 1");
    const auto portuguese = in_view();
    bench.Click("rehearsals.toggle");
    bench.Click("rehearsal.2");
    Check(!bench.Ask("panel").Find("rehearsal")->Find("opening_marks"), "another list has no review clock");
    bench.Click("check.0.ok");  // same ID, another plan
    Check(bench.Ask("panel rehearsal " + other).Find("ok")->yes &&
          !bench.Ask("panel").Find("rehearsal")->Find("opening_marks"), "another review with the same revision has no borrowed times");
    bench.Click("rehearsals.toggle");
    bench.Click("rehearsal.1");
    const auto back = marks();
    Check(back.size() == 1 && back[0].Find("at")->text == when && back[0].Find("mark")->text == "not ok",
          "switching language and plans preserves the matching observation");
    Check(in_view() == portuguese, "switching plans restores the selected row in Portuguese");
    bench.Click("check.0.not_ok");
    Check(marks().empty() && in_view() == portuguese, "clearing removes the time without moving the selection");
    bench.Click("check.0.ok");
    Check(marks().size() == 1 && in_view() == portuguese, "the Portuguese timestamp still fits on the selected item");
    const auto bytes = bench.Kept(review);
    Check(bytes.find("opening_marks") == std::string::npos && bytes.find("Nesta abertura") == std::string::npos &&
          bench.Kept(ordinary) == kList, "neither transient times nor translated annotations reach a checklist");
    bench.panel.reset();
    open();
    Check(marks().empty() && bench.Ask("panel").Find("list")->Find("marked")->number == 1,
          "a new opening sees only the persisted verdict");
    bench.panel.reset();
    bench.Start();
    Check(bench.Ask("panel list rehearsals \"" + path.string() + "\"").Find("ok")->yes &&
          !bench.Ask("panel").Find("rehearsal")->Find("opening_marks"), "an ordinary start stays ordinary after loading a plan");
}

void RealCatalog(const fs::path& path, std::size_t ready, std::size_t steps) {
    std::string why;
    const auto catalog = ds2::ReadRehearsalCatalog(path, why);
    Check(catalog && catalog->plans.size() == ready, "all ready plans from the source catalog are installed");
    std::size_t loaded_steps = 0;
    for (const auto& plan : catalog->plans) loaded_steps += plan.list.items.size();
    Check(loaded_steps == steps, "the native reader retains every step of every ready plan");

    Bench bench;
    const auto ordinary = bench.folder / "checklist.json";
    Write(ordinary, kList);
    bench.Start();
    Check(bench.Ask("panel list rehearsals \"" + path.string() + "\"").Find("ok")->yes, "the temporary real catalog loads");
    bench.OpenIt();
    bench.Click("tab.run");
    bench.Click("rehearsals.toggle");
    const auto choose = [&](std::size_t index) {
        const auto name = "rehearsal." + std::to_string(index);
        ScrollTo(bench, name);
        bench.Click(name);
    };
    const std::string last_button = "rehearsal." + std::to_string(ready);
    Check(!bench.Ask("panel where " + last_button).Find("ok")->yes, "the real last plan begins below the viewport");
    for (std::size_t index = 0; index <= ready; ++index) ScrollTo(bench, "rehearsal." + std::to_string(index));
    choose(ready);
    const auto& last = catalog->plans.back();
    const auto checked = bench.Ask("panel");
    Check(checked.Find("open")->yes && checked.Find("tab")->text == "run" &&
          checked.Find("rehearsal")->Find("id")->text == last.id &&
          checked.Find("list")->Find("items")->number == static_cast<double>(last.list.items.size()),
          "choosing the actual last plan keeps the visor menu open and shows all of its steps");
    const auto last_step = "check." + std::to_string(last.list.items.size() - 1) + ".ok";
    ScrollTo(bench, last_step);
    bench.Click(last_step);
    bench.Click("rehearsals.toggle");
    choose(1);
    bench.Ask("panel set ui_language 1");
    bench.Click("rehearsals.toggle");
    choose(ready);
    const auto portuguese = bench.Ask("panel");
    Check(portuguese.Find("list")->Find("title")->text == last.list.Title(core::UiLanguage::Portuguese) &&
          portuguese.Find("list")->Find("marked")->number == 1,
          "the same result remains on the actual last plan after switching plans and language");
    bench.Click("rehearsals.toggle");
    choose(0);
    const auto restored = bench.Ask("panel");
    Check(restored.Find("open")->yes && restored.Find("language")->text == "pt-BR" &&
          restored.Find("rehearsal")->IsNull() && restored.Find("list")->Find("title")->text == "Try it" &&
          bench.Kept(ordinary) == kList, "returning to default keeps its original file and the current language");
    const auto persisted = core::ReadChecklist(bench.Kept(last.path), why);
    Check(persisted && persisted->items.back().mark == core::Mark::Ok, "the last real step has its exact result on disk");
    std::printf("Actual catalog: %zu ready plans, %zu steps, %s through %s\n",
                ready, steps, catalog->plans.front().id.c_str(), last.id.c_str());
}

}  // namespace

int main(int argc, char* argv[]) {
    {
        ds2::Panel panel({});
        Check(Parse(panel.Command("panel set ui_language 1")).Find("language") != nullptr &&
              ds2::PlayerFit().language() == core::UiLanguage::Portuguese, "the VR language setting reaches the shared preferences");
        const auto saved = core::Fit::FromJson(ds2::PlayerFit().Json());
        Check(saved && saved->language() == core::UiLanguage::Portuguese, "the selected language survives saving and reopening");
        panel.Command("panel set ui_language 0");
        Check(ds2::PlayerFit().language() == core::UiLanguage::English, "English can be selected again");
    }
    MenuInstructions(core::UiLanguage::English);
    MenuInstructions(core::UiLanguage::Portuguese);
    MappedInstructions(core::UiLanguage::English);
    MappedInstructions(core::UiLanguage::Portuguese);
    LanguageSetting();
    LadderPlacement(core::UiLanguage::English);
    LadderPlacement(core::UiLanguage::Portuguese);
    VehicleVisor(core::UiLanguage::English);
    VehicleVisor(core::UiLanguage::Portuguese);
    Notices();
    Scenes();
    Tips();
    TranslatedChecklist();
    ExplainedChecklist();
    RehearsalPicker();
    OpeningMarks("review-r45", "review-r46");
    OpeningMarks("review-r46", "review-r45");
    OpeningMarks("review-r47", "review-r46");
    if (argc == 4) RealCatalog(argv[1], std::strtoul(argv[2], nullptr, 10), std::strtoul(argv[3], nullptr, 10));
}
