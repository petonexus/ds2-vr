// Both choices start in the headset. Measuring the arms never moves the centre of the view.
#include "ds2/panel.h"

namespace ds2 {

std::optional<core::RecenterRequest> Panel::PendingRecenter() const {
    const std::lock_guard lock(lock_);
    return open_ ? recenter_ : std::nullopt;
}

void Panel::RecenterResult(core::RecenterResult result) {
    const std::lock_guard lock(lock_);
    if (!open_ || !recenter_ || recenter_->id != result.id) return;
    recenter_.reset();
    recentered_ = result.applied;
    Refresh();
}

void Panel::ArmRow() {
    using Step = core::MeasureArms::Step;
    const auto tr = [this](const char* en, const char* pt) { return core::UiText(fit_.language(), en, pt); };
    const auto reach = fit_.arm_reach();
    auto& row = view_.arms.emplace();
    row.measuring = arms_.active();
    row.can_measure = !keep_fit_;
    row.can_reset = row.can_measure && !row.measuring && reach.measured();
    if (keep_fit_) {
        row.hint = tr("Could not read your settings. Reopen the game.", "Falha ao ler os ajustes. Reabra o jogo.");
        return;
    }
    switch (arms_.step()) {
    case Step::Spread:
        row.hint = tr("Face forward. Spread both arms comfortably.\nRelease both triggers and Grips.",
                      "Olhe à frente e abra os braços sem forçar.\nSolte os gatilhos e os Grips.");
        break;
    case Step::Tracking:
        row.hint = tr("Move the controllers slightly forward.\nKeep both arms apart.",
                      "Traga os controles um pouco à frente.\nMantenha os braços abertos.");
        break;
    case Step::Hold:
        row.hint = tr("Hold still for 1 s with both arms out.", "Mantenha os braços abertos e parados por 1 s.");
        break;
    case Step::Expired:
        row.hint = tr("Time ran out. No change. Measure again.", "Tempo esgotado. Nada mudou. Meça de novo.");
        break;
    case Step::Done: case Step::Idle:
        if (reach.measured()) {
            row.hint = tr("Brace at ", "Apoio a ") + std::to_string(reach.OutCm(0)) + tr(" cm left and ", " cm à esquerda e ") +
                       std::to_string(reach.OutCm(1)) + tr(" cm right.\nYou can bend your elbows.", " cm à direita.\nVocê pode dobrar os cotovelos.");
        } else row.hint = tr("45 cm per side. Measure your comfortable reach.", "45 cm por lado. Meça a abertura confortável.");
        break;
    }
}

void Panel::ArmAction(render::PanelAction::Kind action) {
    if (keep_fit_) return;
    if (action == render::PanelAction::Kind::ResetArms) {
        if (!view_.arms->can_reset) return;
        arms_ = {};
        fit_.SetArmReach({});
        SetPlayerFit(fit_);
        SaveFit();
    } else if (arms_.active()) arms_ = {};
    else arms_.Start(last_);
    ArmRow();
}

void Panel::ReadArms(const xr::ControllerFrame& controllers, const std::optional<core::EyePair>& eyes, std::uint64_t now) {
    // An invisible control must never change the player's profile.
    if (!open_ || !controllers.focused || ui_.tab() != render::PanelTab::Settings || ui_.Place().group != 1 ||
        !ui_.Rect("arms.measure")) {
        arms_ = {};
        ArmRow();
        return;
    }
    const auto relaxed = [](const xr::HandInput& hand) {
        return hand.active && !hand.trigger_inactive && !hand.squeeze_inactive && hand.trigger <= .4f && hand.squeeze <= .4f;
    };
    const auto before = arms_.step();
    const bool released = relaxed(controllers.input.left) && relaxed(controllers.input.right);
    if (const auto measured = arms_.Follow(now, eyes, xr::GripsOf(controllers), released)) {
        fit_.SetArmReach(*measured);
        SetPlayerFit(fit_);
        SaveFit();
        tick_ = core::StrongerTick(tick_, {.65f, 90});
    }
    if (arms_.step() != before) ArmRow();
}

}  // namespace ds2
