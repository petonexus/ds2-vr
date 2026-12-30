// The player's settings. The checklist and development switches stay on the development host.
#include "ds2/panel.h"

#include <windows.h>

#include <algorithm>

#include "ds2/eye_fsr.h"
#include "ds2/eyes.h"
#include "ds2/issues.h"
#include "ds2/panel_copy.h"
#include "ds2/player_fit.h"

namespace ds2 {
namespace {

enum Row : std::size_t { MarkNow, ImageType, Quality, Record, MakeZip, Frames, HeadsetRate, RowCount };

enum Group : std::size_t { Picture, Comfort, Advanced, ReportGroup, Performance, Experimental };

int OutputCeiling(const core::PlayerOptions& options, const PictureNow& picture) {
    return !options.frames || picture.ofxr_loaded || fsr::Player() ? 2 : 3;
}

std::string RateText(unsigned hz) {
    return hz ? std::to_string(hz) + " Hz" : "-- Hz";
}

}  // namespace

void Panel::Welcome(core::UiLanguage language) {
    const std::lock_guard lock(lock_);
    player_ = true;
    ideas_.clear();
    list_.reset();
    rehearsals_.reset();
    welcome_ = !fit_.Player().guided;
    if (!known_player_) fit_.SetLanguage(language);
    SetPlayerFit(fit_);
    SetEyeScale(fit_.Get(RenderScaleKey()) / 100);
    Refresh();
}

void Panel::NoteTips(const core::TipMemory& learned) {
    const std::lock_guard lock(lock_);
    if (fit_.SetTips(learned)) Changed(core::FitKey::TipsSeen);
}

void Panel::SetWheelTutorial(int stage) {
    const std::lock_guard lock(lock_);
    ChangeWheelTutorial(stage);
}

void Panel::ChangeWheelTutorial(int stage) {
    if (!player_ || stage < 0 || stage > core::WheelTutorial::kDone || fit_.WheelTutorial() == stage) return;
    fit_.Player().wheel_tutorial = stage;
    Changed(core::FitKey::TipsSeen);
}

std::size_t Panel::PlayerGroup(core::FitKey key) {
    using enum core::FitKey;
    switch (key) {
    case CameraHeight: case TurnDegrees: case SmoothTurn: case BoardHeight: case TruckSeat: case MotorcycleSeat:
    case ClimbWithBoth: case ImmersiveClimbing: case VehicleVisor:
    case SceneWay: case RoomEyes: case TipsWhen: case Tips: case TipsSeen: return Comfort;
    case OwnRenderScale: case RenderScale: return Picture;
    case FpsOverlay: return Performance;
    case LadderPlacement: case AimWeight: case BoardLean: return Experimental;
    default: return Advanced;
    }
}

bool Panel::ProblemChanged() {
    return problem_version_ != PlayerIssues().version.load();
}

std::string Panel::PlayerScaleHint(core::FitKey key) const {
    const auto tr = [this](const char* en, const char* pt) { return core::UiText(fit_.language(), en, pt); };
    const bool current = key == RenderScaleKey();
    if (!picture_.pico_limit) return current ? tr("Current session. Steps of 5%.", "Sessão atual. Passos de 5%.") :
                                             tr("Next launch. Steps of 5%.", "Ao reabrir. Passos de 5%.");
    const auto cap = tr("PICO · Up to ", "PICO · Até ") + std::to_string(picture_.pico_limit) + tr("% for now.", "% por enquanto.");
    return cap + (current ? tr("\nYour choice stays saved.", "\nSua escolha fica salva.") :
                            tr("\nEdit for next launch.", "\nAjuste para quando reabrir."));
}

// Show the effective output limit even if a layer loads while the panel is open.
// The saved Maximum comes back in compatible modes until the player chooses a different size.
void Panel::UpdatePlayerImage() {
    const auto tr = [this](const char* en, const char* pt) { return core::UiText(fit_.language(), en, pt); };
    const auto& options = fit_.Player();
    const char* limits[] = {"1280 x 1440", "1536 x 1728", "1792 x 2016", "2048 x 2304"};
    const bool ofxr_limit = picture_.ofxr_loaded && options.quality == 3;
    const int ceiling = OutputCeiling(options, picture_);
    const int size = std::min(options.quality, ceiling);
    const char* quality[] = {tr("Light", "Leve"), tr("Medium", "Média"), tr("Detail", "Detalhe"), tr("Maximum", "Máxima")};
    view_.settings[Quality] = {tr("Output limit per eye", "Limite de saída por olho"), "", quality[size],
                               size > 0, size < ceiling, Picture};
    auto& pixels = view_.settings[Quality].hint;
    pixels = std::string(ofxr_limit ? tr("With OFXR up to ", "Com OFXR até ") : tr("Next launch up to ", "Ao reabrir até ")) + limits[size];
    if (const auto rendered = RenderSize(picture_, fit_.language()); !rendered.empty()) pixels += "\n" + rendered;
    auto& hint = view_.settings[ImageType].hint;
    if (player_image_hint_.empty() && !picture_.ofxr_loaded)
        hint = tr("Stereo at 80%. Radeon performance is unverified.", "Estéreo a 80%. Desempenho em Radeon ainda não verificado.");
    else if (picture_.offered && form_ == PictureForm::OneEye && picture_.room.build_failed)
        hint = EyeBuildWarning(fit_.language());
    else if (picture_.ofxr_loaded)
        hint = options.frames ? tr("OFXR loaded. Check rates with F6.", "OFXR carregado. Confira as taxas com F6.") :
                                tr("Stereo. Choose Disable and exit OFXR.", "Estéreo. Use Disable e saia do OFXR.");
    else if (options.frames)
        hint = picture_.offered ? tr("Native Framegen now. Stereo on restart.", "Native Framegen agora. Estéreo ao reabrir.") :
                                  tr("Stereo. Profiles need Native Framegen.", "Estéreo. Perfis exigem Native Framegen.");
    else if (!picture_.offered && picture_.drawn > 0)
        hint = tr("Stereo now. Native Framegen requested.", "Estéreo agora. Native Framegen solicitado.");
    // Saving a generator changes the next launch. Keep reporting the current picture until it changes.
    else if (picture_.offered && !picture_.changing && form_ == PictureForm::Sharp && form_ != player_choice_)
        hint = tr("Using Balanced for now.", "Balanced por enquanto.");
    else if (form_ != player_choice_ || picture_.changing || !picture_.offered)
        hint = player_image_hint_;
    else if (picture_.full && form_ != PictureForm::Sharp)
        hint = picture_.room.refused ?
            tr("Balanced now. Restart the game to retry.", "Balanced agora. Reabra o jogo para tentar de novo.") :
            tr("Using Balanced for now.", "Balanced por enquanto.");
    else if (picture_.both && form_ == PictureForm::OneEye)
        hint = tr("Drawing both eyes for now.", "Desenhando os dois olhos por enquanto.");
    else hint = player_image_hint_;
    // A temporary cap can change while both the selected scale and the measured pixels stay the same.
    for (std::size_t i = player_rows_; i < rows_.size(); ++i)
        if (rows_[i] == core::FitKey::RenderScale || rows_[i] == core::FitKey::OwnRenderScale)
            view_.settings[i].hint = PlayerScaleHint(rows_[i]);
}

std::string Panel::PlayerImageTold() const {
    const auto& image = view_.settings[ImageType];
    const auto& quality = view_.settings[Quality];
    const auto& rate = view_.settings[HeadsetRate];
    std::string told = image.value + " | " + image.hint + " | " + view_.settings[Frames].hint + " | " + quality.value + " | " + quality.hint;
    told += " | " + rate.label + " | " + (rate.read_only ? rate.value : rate.less ? rate.on : rate.off) + " | " + rate.hint;
    for (std::size_t i = player_rows_; i < rows_.size(); ++i) {
        if (rows_[i] == core::FitKey::RenderScale || rows_[i] == core::FitKey::OwnRenderScale)
            told += " | " + view_.settings[i].hint + " | " + view_.settings[i].value;
    }
    return told;
}

bool Panel::ShowingPerformance() const {
    return open_ && player_ && ui_.tab() == render::PanelTab::Settings && ui_.Place().group == Performance;
}

std::string Panel::PerformanceTold() const {
    if (!player_ && open_ && !comparing_) return view_.dev_rates;
    if (!ShowingPerformance()) return {};
    std::string text;
    for (std::size_t i = performance_begin_; i < view_.settings.size(); ++i) {
        const auto& row = view_.settings[i];
        text += row.label + " | " + row.value + " | " + row.hint + "\n";
    }
    return text;
}

void Panel::UpdatePerformance(std::uint64_t now) {
    // The OpenXR period can change without a change of image or a settings refresh.
    if (const auto hz = HeadsetHz(period_ns_); hz != player_hz_) UpdatePlayerRate(hz);
    if (!ShowingPerformance()) {
        next_performance_ = 0;
        return;
    }
    if (now < next_performance_) return;
    next_performance_ = now + 500;
    PerformanceRows();
}

// Five lines fit without scrolling. The page uses the existing session sample, never a new GPU or game query.
void Panel::PerformanceRows() {
    const auto tr = [language = fit_.language()](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    auto& rows = view_.settings;
    rows.resize(performance_begin_);
    const auto line = [&](const char* label, const std::string& hint, const std::string& value) {
        rows.push_back({label, hint, value, false, false, Performance, -1, {}, {}, true});
    };
    const auto unavailable = tr("No reading", "Sem leitura");
    const auto& now = picture_;
    const auto hz = RateText(HeadsetHz(period_ns_));
    line(tr("Real pairs/s", "Pares reais/s"), tr("Last second · OpenXR refresh rate", "Último segundo · Frequência OpenXR"),
         (now.pairs ? std::to_string(now.pairs) : "--") + " · " + hz);

    const auto mode = [&](bool own) { return own ? "Native Framegen" : tr("Native without Framegen", "Nativo sem Framegen"); };
    const auto& saved = fit_.Player();
    const auto next = now.ofxr_loaded && !saved.frames ? tr("Requested · ", "Pedido · ") : tr("Next launch · ", "Ao reabrir · ");
    line(tr("Session mode", "Modo da sessão"), std::string(next) + mode(!saved.frames),
         now.drawn > 0 ? mode(now.offered) : unavailable);

    const bool radeon = fsr::Player();
    const bool known = now.pairs && (views_sent_ == 1 || views_sent_ == 2);
    const bool one = known && views_sent_ == 1;
    const bool failed = !radeon && now.offered && form_ == PictureForm::OneEye && now.room.build_failed;
    const auto active = [&] {
        if (failed) return EyeBuildWarning(fit_.language());
        if (!now.pairs) return unavailable;
        if (now.ofxr_loaded) return tr("OFXR loaded. Check F6.", "OFXR carregado. Confira com F6.");
        if (radeon || !now.offered) return tr("Stereo this session.", "Estéreo nesta sessão.");
        if (now.changing) return tr("Changing profile.", "Trocando de perfil.");
        if (known && !one && (now.full || form_ == PictureForm::Sharp)) return tr("Balanced image now.", "Imagem Balanced agora.");
        if (known && !one && form_ == PictureForm::Whole && larger_) return tr("Now using Quality.", "Usando Quality agora.");
        if (!now.full && form_ == PictureForm::OneEye && one)
            return larger_ ? tr("Now using Performance.", "Usando Performance agora.") :
                             tr("Performance, no enlargement.", "Performance sem ampliação.");
        return tr("Active profile unconfirmed.", "Perfil em uso sem confirmação.");
    };
    line(tr("Selected profile", "Perfil escolhido"), active(),
         radeon ? "AMD FSR" : saved.frames ? tr("Stereo", "Estéreo") : std::string(FormWords(player_choice_, fit_.language()).label));
    const bool needs_one = !radeon && now.offered && (form_ == PictureForm::OneEye || (!saved.frames && player_choice_ == PictureForm::OneEye));
    const auto views = one ? tr("1 view", "1 vista") : known ? tr("2 views", "2 vistas") : unavailable;
    const auto note = !known ? tr("Waiting for a sample.", "Aguardando uma amostra.") :
                      one ? tr("One Eye builds the other view.", "One Eye reconstrói a outra vista.") :
                      failed ? tr("Switch profiles and back to retry.", "Troque de perfil e volte para tentar de novo.") :
                      needs_one ? tr("One Eye inactive on this pair.", "One Eye inativo neste par.") :
                                  tr("Both views drawn by the game.", "O jogo desenhou as duas vistas.");
    line(tr("Last game submission", "Último envio do jogo"), note, views);

    const auto input = RenderSize(now, fit_.language());
    const auto prefix = now.measured_single[0] ? "" : tr("Per eye · ", "Por olho · ");
    const auto scale = now.pico_limit ? tr("Render scale · PICO", "Escala de renderização · PICO") :
                                        tr("Render scale", "Escala de renderização");
    line(scale, std::string(prefix) + (input.empty() ? unavailable : input),
         now.drawn > 0 ? std::to_string(now.drawn) + " %" : unavailable);
}

void Panel::UpdatePlayerRate(unsigned hz) {
    player_hz_ = hz;
    const auto& options = fit_.Player();
    auto& row = view_.settings[HeadsetRate];
    const auto tr = [this](const char* en, const char* pt) { return core::UiText(fit_.language(), en, pt); };
    const auto current = "OpenXR " + RateText(hz);
    if (options.frames || (hz != 72 && hz != 80)) {
        row = {tr("Headset refresh rate", "Frequência do visor"),
               hz ? tr("Change it in the headset app.", "Altere no aplicativo do visor.") :
                    tr("Waiting for a reading.", "Aguardando uma leitura."),
               current, false, false, Picture, -1, {}, {}, true};
        return;
    }
    const bool economy = hz == 72 ? options.triple72 : options.quad80;
    const auto target = hz == 72 ?
        (economy ? tr("24 pairs/s × 3", "24 pares/s × 3") : tr("36 pairs/s × 2", "36 pares/s × 2")) :
        (economy ? tr("20 pairs/s × 4", "20 pares/s × 4") : tr("26.7 pairs/s × 3", "26,7 pares/s × 3"));
    const auto label = hz == 72 ? tr("72 Hz preference", "Preferência para 72 Hz") : tr("80 Hz preference", "Preferência para 80 Hz");
    const auto hint = tr("Now · ", "Agora · ") + current + tr("\nAt ", "\nAo reabrir em ") + RateText(hz) +
                      tr(" on restart · ", " · ") + target;
    row = {label, hint, "", economy, !economy,
           Picture, -1, tr("Standard", "Padrão"), tr("Economy", "Economia")};
}

void Panel::PlayerRows() {
    auto& issues = PlayerIssues();
    problem_version_ = issues.version;
    const auto language = fit_.language();
    const auto tr = [language](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    view_.run = false;
    view_.wheel_tutorial = fit_.On(core::FitKey::TipsWhen) ? fit_.WheelTutorial() : -1;
    view_.groups = {{tr("Picture", "Imagem"), render::PanelSign::Picture}, {tr("Comfort", "Conforto"), render::PanelSign::View},
                    {tr("Advanced", "Avançado"), render::PanelSign::Gear}, {tr("Report", "Relatório"), render::PanelSign::New},
                    {tr("Frame stats", "Desempenho"), render::PanelSign::Compare}, {"Experimental", render::PanelSign::Flask}};
    for (const auto& row : GuideWords(language, fit_.MenuBinding()))
        view_.guide.push_back({std::string(row.control), std::string(row.world), std::string(row.menu)});
    const auto& options = fit_.Player();
    auto& rows = view_.settings;
    rows.resize(RowCount);
    const unsigned count = issues.count;
    const auto marks = count ? std::string(tr("Marked this session: ", "Marcas na sessão: ")) + std::to_string(count) :
                               std::string(tr("Save the time for the report.", "Anote o momento no relatório."));
    rows[MarkNow] = {tr("Mark problem now", "Marcar problema agora"), marks, "", false, true, ReportGroup, -1, "", tr("Mark", "Marcar")};
    const auto form = player_choice_ = kPictureForms[options.picture];
    const auto copy = FormWords(form, language);
    player_image_hint_ = copy.hint;
    const auto label = options.frames ? tr("Stereo", "Estéreo") : std::string(copy.label);
    rows[ImageType] = {tr("Picture profile", "Perfil de imagem"), "", label, !options.frames && options.picture > 0,
                       !options.frames && options.picture < 2, Picture};
    if (fsr::Player()) {
        player_image_hint_ = {};
        rows[ImageType] = {tr("Picture", "Imagem"), "", "AMD FSR", false, false};
    }
    UpdatePlayerImage();
    using Mode = Issues::Mode;
    const auto mode = issues.record.load();
    auto details = tr("Keeps all files locally, up to 200 MB each.", "Guarda tudo no PC, até 200 MB por arquivo.");
    const char* value;
    switch (mode) {
    case Mode::Off: value = tr("Off", "Desligada"); break;
    case Mode::Session: value = tr("This session", "Nesta sessão"); break;
    case Mode::Always: value = tr("Always", "Sempre"); break;
    case Mode::Reading: value = tr("Reading...", "Lendo..."); break;
    case Mode::Unknown:
        value = tr("Unknown", "Incerta");
        details = tr("Cannot verify the setting. Press - to turn off.", "Ajuste não confirmado. Use - para desligar.");
        break;
    case Mode::FailedAlways: case Mode::FailedOff:
        value = tr("Failed", "Falha");
        details = mode == Mode::FailedAlways ?
            tr("Still on next time. Press - to turn off.", "Continua ligada na próxima. Use - para desligar.") :
            tr("Press - to confirm recording is off.", "Use - para confirmar a desativação.");
        break;
    case Mode::Stopped:
        value = tr("Off", "Desligada");
        details = tr("Restart the game before recording again.", "Reinicie o jogo para voltar a gravar.");
        break;
    default:
        value = tr("Saving...", "Salvando...");
        details = tr("Wait for confirmation before leaving.", "Aguarde a confirmação antes de sair.");
    }
    rows[Record] = {tr("Detailed recording", "Gravação detalhada"), details, value,
                    Issues::Next(mode, false) != mode, Issues::Next(mode, true) != mode, ReportGroup};
    const auto report = issues.report.load();
    const auto text = report == Issues::Result::Saved ? tr("Saved to %LOCALAPPDATA%\\ds2vr", "Salvo em %LOCALAPPDATA%\\ds2vr") :
                      report == Issues::Result::Failed ? tr("Could not save. Check free disk space.", "Falha ao salvar. Confira o espaço em disco.") :
                      Issues::Pending(report) ? tr("Saving...", "Salvando...") :
                      tr("Local ZIP. No hands, images, saves or memory.", "ZIP local. Sem mãos, imagens, saves ou memória.");
    rows[MakeZip] = {tr("Create report", "Criar relatório"), text, "", false, !Issues::Pending(report), ReportGroup, -1, "", tr("Save ZIP", "Salvar ZIP")};
    const auto next = options.frames ? tr("Native without Framegen", "Nativo sem Framegen") : "Native Framegen";
    rows[Frames] = {tr("Frame generation", "Geração de quadros"), std::string(tr("For next launch · ", "Para a próxima · ")) + next,
                    "", options.frames > 0, options.frames == 0, Picture, -1, tr("Native", "Nativa"), tr("Off", "Desligada")};
    if (options.ultra) rows[Frames].hint += tr("\nSaved preset · Ultra Performance", "\nPredefinição salva · Ultra Performance");
    UpdatePlayerRate(HeadsetHz(period_ns_));
    player_rows_ = RowCount;
    rows_.assign(player_rows_, core::FitKey::Count);
}

void Panel::PlayerAction(std::size_t row, bool more) {
    auto& issues = PlayerIssues();
    auto& options = fit_.Player();
    const int step = more ? 1 : -1;
    switch (row) {
    case MarkNow: issues.Mark(GetTickCount64()); return;
    case Record: issues.StepRecording(more); return;
    case MakeZip: issues.Request(); return;
    case ImageType:
        if (options.frames || fsr::Player()) return;
        options.picture = std::clamp(options.picture + step, 0, 2);
        if (RenderScaleKey() == core::FitKey::OwnRenderScale) ChoosePictureForm(kPictureForms[options.picture]);
        break;
    case Quality: {
        const int ceiling = OutputCeiling(options, picture_);
        const int current = std::min(options.quality, ceiling);
        const int next = std::clamp(current + step, 0, ceiling);
        if (next == current) return;
        options.quality = next;
        break;
    }
    case Frames: options.frames = more ? 1 : 0; break;
    case HeadsetRate: {
        if (options.frames || (player_hz_ != 72 && player_hz_ != 80)) return;
        auto& economy = player_hz_ == 72 ? options.triple72 : options.quad80;
        if (economy == more) return;
        economy = more;
        break;
    }
    default: return;
    }
    SaveFit();
    Refresh();
}

}  // namespace ds2
