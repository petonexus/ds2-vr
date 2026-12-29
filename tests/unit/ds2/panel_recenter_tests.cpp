#include "ds2/qpc.h"
#include "ds2/panel_copy.h"
#include "panel_bench.h"

namespace {

using namespace panel_test;
using core::FitKey;

void BoardHeightSurvivesReopeningTheProfile() {
    Bench bench;
    Check(bench.Ask("panel set camera_height_cm 2").Find("ok")->yes, "set the walking fit");
    Check(bench.Ask("panel set truck_seat_cm -3").Find("ok")->yes, "set the truck fit");
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179, true, true});
    Check(bench.Ask("panel").Find("height_control")->text == "board_height_cm", "the board uses its own height row");
    bench.OpenIt();
    Check(bench.Ask("panel where recenter").Find("ok")->yes, "the settings panel offers the current posture's recenter command");
    bench.Click("recenter");
    const auto request = bench.panel->PendingRecenter();
    Check(request && request->posture == core::CalibrationPosture::Board, "the recenter request keeps the board posture from opening");
    bench.panel->RecenterResult({request->id, false});
    bench.Click("setting.0.more");
    const auto persisted = core::Fit::FromJson(bench.Kept(bench.folder / "fit.json"));
    Check(persisted && persisted->Get(core::FitKey::CameraHeight) == 2 && persisted->Get(core::FitKey::TruckSeat) == -3 &&
              persisted->Get(core::FitKey::BoardHeight) == 1,
          "the menu persists only the adjustment for the observed board posture");
    bench.Start();
    Check(bench.Fit("board_height_cm") == 1, "the next panel loads the saved board adjustment");
}

void RecenterFeedbackBelongsToTheActiveClick() {
    Bench bench;
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179});
    bench.OpenIt();
    const auto note = [&] { return bench.Ask("panel").Find("recenter_note")->text; };
    bench.Click("recenter");
    const auto first = bench.panel->PendingRecenter();
    Check(first && note() == "Recentering...", "show pending while the arm tick is outstanding");
    const auto still_pending = bench.panel->PendingRecenter();
    Check(still_pending && still_pending->id == first->id, "the outstanding click keeps its identity across frames");
    bench.Click("recenter");
    const auto second = bench.panel->PendingRecenter();
    Check(second && second->id > first->id, "another click replaces the previous pending request");
    bench.panel->RecenterResult({first->id, true});
    Check(note() == "Recentering..." && bench.panel->PendingRecenter(), "the old success cannot confirm a newer click");
    bench.panel->RecenterResult({second->id, false});
    Check(note() == "Could not recenter. Retry." && !bench.panel->PendingRecenter(), "show cancellation and retire the rejected click");
    bench.panel->RecenterResult({second->id, true});
    Check(note() == "Could not recenter. Retry.", "a late success cannot change a completed cancellation");

    bench.Click("recenter");
    const auto before_close = bench.panel->PendingRecenter();
    Check(before_close.has_value(), "queue another request before closing");
    bench.Ask("panel close");
    Check(note().empty() && !bench.panel->PendingRecenter(), "closing removes the request from the frame path");
    bench.Frames(3);
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179});
    bench.OpenIt();
    Check(note().empty(), "the next opening starts with no feedback");
    bench.Click("recenter");
    const auto reopened = bench.panel->PendingRecenter();
    Check(reopened && reopened->id > before_close->id, "a request in the next opening has a unique identity");
    bench.panel->RecenterResult({before_close->id, false});
    Check(note() == "Recentering..." && bench.panel->PendingRecenter(), "an earlier opening cannot cancel the current click");
    bench.panel->RecenterResult({reopened->id, true});
    Check(note() == "Recentered" && !bench.panel->PendingRecenter(), "matching application confirms the reference once");
}

void MotorcycleUsesItsOwnHeightAndReference() {
    Bench bench;
    Check(bench.Ask("panel set camera_height_cm 5").Find("ok")->yes, "set a different walking offset");
    ds2::CameraFit(ds2::QpcSeconds(), {false, {}, false, true, true});
    bench.OpenIt();
    Check(bench.Ask("panel").Find("height_control")->text == "motorcycle_seat_cm",
          "the panel opens on the active motorcycle seat");
    bench.Click("setting.0.more");
    Check(bench.Fit("motorcycle_seat_cm") == -8 && bench.Fit("camera_height_cm") == 5,
          "the motorcycle height row does not change the walking offset");
    bench.Click("recenter");
    const auto request = bench.panel->PendingRecenter();
    Check(request && request->posture == core::CalibrationPosture::Motorcycle, "the recenter request names the motorcycle");
}

void SwitchingLanguageKeepsTheRecenterRequest() {
    Bench bench;
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179, true, true});
    bench.OpenIt();
    bench.Click("recenter");
    const auto first = bench.panel->PendingRecenter();
    Check(first && bench.Ask("panel set ui_language 1").Find("ok")->yes, "switch the open panel to Portuguese");
    const auto note = [&] { return bench.Ask("panel").Find("recenter_note")->text; };
    Check(note() == "Centralizando...", "the pending status also changes language");
    Check(ds2::FitWords(FitKey::BoardHeight, core::UiLanguage::Portuguese).label == "Altura na prancha",
          "the board's independent height row follows the language");
    bench.panel->RecenterResult({first->id, true});
    Check(note() == "Centralizado", "a pending localized click was still applied");
    bench.Ask("panel set ui_language 0");
    Check(note() == "Recentered", "existing feedback follows another language switch");
}

}  // namespace

int main() {
    BoardHeightSurvivesReopeningTheProfile();
    RecenterFeedbackBelongsToTheActiveClick();
    MotorcycleUsesItsOwnHeightAndReference();
    SwitchingLanguageKeepsTheRecenterRequest();
}
