#include "ds2/panel.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <span>
#include <utility>

#include "core/controls.h"
#include "core/gesture_art.h"
#include "core/json.h"
#include "ds2/eye_fsr.h"
#include "ds2/eyes.h"
#include "ds2/foot_eyes.h"
#include "ds2/panel_copy.h"
#include "ds2/player_fit.h"
#include "ds2/qpc.h"
#include "ds2/room_view.h"

namespace ds2 {
namespace {

// It stands 1.25 m before the head, about where the lenses of a headset focus, a little below the level of the eyes and as wide
// as it is far: the picture sets the height. The strip is the foot of the same picture, and the plane goes down until that foot is
// 25 to 30 degrees below the eyes: straight ahead stays free, and a short look down reads it.
constexpr float kAway = 1.25f, kBelow = 10.0f, kStripBelow = 13.0f, kMetres = 1.25f;
// The trigger and the grips switch on and off at two levels, so a hand that trembles at one does not flicker.
constexpr float kPullOn = 0.6f, kPullOff = 0.4f, kSqueezeOn = 0.7f, kSqueezeOff = 0.4f;
// What the right hand feels: a light tick for a new item under the pointer, and a firm one for a click that lands.
constexpr core::Tick kHover{0.15f, 12}, kLand{0.5f, 30};
// How near to what the game has a finger must come, and how near the centre a stick, before the player's own is the game's again.
constexpr float kNear = 0.15f, kAtRest = 0.3f;
constexpr Withheld kAll{true, true, true, true, true, true, true};
// How shut a hand is for the game's HandGrab (core/hand_grab.cpp): a grip or a trigger closes it past 0.7 and opens it only below 0.4.
constexpr float kCloses = 0.7f, kOpens = 0.4f;
constexpr const char* kTabs[]{"settings", "run", "controls", "guide"};
constexpr std::size_t kFits = static_cast<std::size_t>(core::FitKey::Count);
constexpr std::size_t kPictureGroup = 3;  // followed by the optional comparison and Experimental
// The drawings of these names (core/gesture_art.h), without those that are none.
template <typename Names>
std::vector<std::vector<core::ArtShape>> ArtOf(const Names& names) {
    std::vector<std::vector<core::ArtShape>> drawn;
    for (const auto& name : names)
        if (auto shapes = core::ReadArt(core::ArtNamed(name)); !shapes.empty()) drawn.push_back(std::move(shapes));
    return drawn;
}

// The hand as the game is to see it while the panel is open: nothing pressed or pushed, but the fingers as they were in `kept`.
// The body feed curls the fingers from the trigger, the grip and the thumb, and the game lets go of a piece of cargo in a hand
// that reads open. The hand stays active, so its arm goes on following it.
void Rest(xr::HandInput& hand, const xr::HandInput& kept) {
    hand = {.active = hand.active, .trigger = kept.trigger, .squeeze = kept.squeeze,
            .thumb_touch = kept.thumb_touch, .stick_inactive = true};
}

// Whether a hand may hold its piece by the trigger alone: the grip is not surely shut (past 0.7 it is, below that it may still be, as
// a hand eased open), and the trigger may be (above 0.4). Any other hand is held by its grip, or holds nothing.
bool HoldsByTrigger(const xr::HandInput& hand) { return hand.squeeze <= kCloses && hand.trigger > kOpens; }

// After closing, give back each control once it matches the held value or has returned to rest.
void GiveBack(xr::HandInput& hand, const xr::HandInput& kept, Withheld& held, bool focused) {
    const bool active = focused && hand.HasInput();
    const auto finger = [active](bool& waiting, float& value, float was, bool missing) {
        if (waiting && active && !missing && std::abs(value - was) <= kNear) waiting = false;
        if (waiting) value = was;
    };
    const auto button = [active](bool& waiting, bool& down, bool missing) {
        if (waiting && active && !missing && !down) waiting = false;
        if (waiting) down = false;
    };
    finger(held.squeeze, hand.squeeze, kept.squeeze, hand.squeeze_inactive);
    finger(held.trigger, hand.trigger, kept.trigger, hand.trigger_inactive);
    if (held.thumb && focused && hand.active && hand.thumb_touch == kept.thumb_touch) held.thumb = false;
    if (held.thumb) hand.thumb_touch = kept.thumb_touch;
    if (held.stick && active && !hand.stick_inactive && std::hypot(hand.stick_x, hand.stick_y) <= kAtRest) held.stick = false;
    if (held.stick) {
        hand.stick_x = hand.stick_y = 0;
        hand.stick_inactive = true;
    }
    button(held.click, hand.stick_click, hand.click_inactive);
    button(held.primary, hand.primary, hand.primary_inactive);
    button(held.secondary, hand.secondary, hand.secondary_inactive);
}

std::optional<std::string> ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Only a missing fit allows the first guide to save defaults. Keep a failed read distinct even after the file is unlocked.
std::optional<core::Fit> ReadFit(const std::filesystem::path& path, bool& keep) {
    struct File {
        HANDLE value;
        ~File() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    };
    const File file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE) {
        keep = GetLastError() != ERROR_FILE_NOT_FOUND;
        return {};
    }
    keep = true;
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(file.value) != FILE_TYPE_DISK || !GetFileInformationByHandle(file.value, &info) ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY) || info.nNumberOfLinks != 1 ||
        info.nFileSizeHigh || info.nFileSizeLow > 1024 * 1024) return {};
    std::string text(info.nFileSizeLow, '\0');
    DWORD read{};
    if (!::ReadFile(file.value, text.data(), info.nFileSizeLow, &read, nullptr) || read != info.nFileSizeLow) return {};
    auto fit = core::Fit::FromJson(text);
    keep = !fit;
    return fit;
}

std::string Refused(std::string_view why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

// The next word of a request, taken off it.
std::string_view Next(std::string_view& text) {
    while (text.starts_with(' ')) text.remove_prefix(1);
    const auto word = text.substr(0, text.find(' '));
    text.remove_prefix(word.size());
    return word;
}

// Where a player would look for it. The numbers of the settings stay as they are: the files, the commands and the tests use them.
std::size_t GroupOf(core::FitKey key) {
    using enum core::FitKey;
    switch (key) {
    case Vibration: case WristAlways: case GlovesOnly: case ClimbWithBoth: case ImmersiveClimbing: case LeanLight: case SoonerHands: case WatchBuzz: case PunchOnB: return 1;
    case ShouldersLower: case BreathPace: case RunPace: case LadderPlacement: return 1;
    case AutoReload: case PhysicalReload: case ImmersiveGrenades: case ThrowStrength: case MagazineOnB: case AimWeight: return 2;
    case SubtitleDistance: case SubtitleBelow: case GameNotices: case RenderScale: case OwnRenderScale: case FpsOverlay: return kPictureGroup;
    default: return 0;  // the eyes, turning, crouching and the player's room
    }
}

// The render scale is one row and one name for a command, whichever kind of frames this session has.
core::FitKey InUse(core::FitKey key) { return key == core::FitKey::RenderScale ? RenderScaleKey() : key; }

// Only the internal drawing size changes the DLSS inputs.
void GiveEyes(const core::Fit& fit) { SetEyeScale(fit.Get(RenderScaleKey()) / 100); }

std::string FitText(const core::Fit& fit) {
    core::Json out;
    for (std::size_t i = 0; i < kFits; ++i) {
        const auto key = static_cast<core::FitKey>(i);
        if (key != core::FitKey::OwnRenderScale) out.Add(core::RangeOf(key).key, fit.Get(InUse(key)));
    }
    return out.Text();
}

}  // namespace

Panel::Panel(std::filesystem::path folder, Log log, FileSaver::Write write, std::optional<RehearsalCatalog> startup,
             core::UiLanguage first_language)
    : folder_(std::move(folder)), log_(std::move(log)), files_([this](const std::string& line) { Say(line); }, std::move(write)) {
    fit_.SetLanguage(first_language);
    if (!folder_.empty()) {
        if (const auto fit = ReadFit(folder_ / "fit.json", keep_fit_)) fit_ = *fit, known_player_ = true;
        else if (keep_fit_) Say("fit.json could not be loaded. Using the standard fit.");
        list_path_ = folder_ / "checklist.json";
        if (const auto text = ReadFile(list_path_)) {
            std::string error;
            list_ = core::ReadChecklist(*text, error);
            if (!list_) Say("checklist.json: " + error);
        }
    }
    SetPlayerFit(fit_);
    GiveEyes(fit_);  // a new version of the mod starts the eyes at the standard again, so the player's own is given anew
    if (startup) {
        if (startup->selected && *startup->selected < startup->plans.size()) {
            const auto& plan = startup->plans[*startup->selected];
            if (plan.id == "review-r45" || plan.id == "review-r46" || plan.id == "review-r47") review_.emplace(Review{plan.id, plan.revision, {}});
        }
        InstallRehearsals(std::move(*startup));
    } else Refresh();
}

bool Panel::Reviewing() const {
    if (!review_ || player_ || kept_list_ || !rehearsals_ || !rehearsal_) return false;
    const auto& plan = rehearsals_->plans[rehearsal_ - 1];
    return plan.id == review_->id && plan.revision == review_->revision;
}

void Panel::Say(const std::string& line) const {
    if (log_) log_("panel: " + line);
}

// What the layout is shown: the fit, the list and the controls as they are now.
void Panel::Refresh() {
    view_ = {};
    ArmRow();
    ui_.SetControls(fit_.Controls());
    view_.can_recenter = true;
    rows_.clear();
    const auto language = fit_.language();
    const auto tr = [language](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    if (recenter_) view_.recenter_note = tr("Recentering...", "Centralizando...");
    else if (recentered_) view_.recenter_note = *recentered_
        ? tr("Recentered", "Centralizado") : tr("Could not recenter. Retry.", "Falha ao centralizar. Tente de novo.");
    const auto offer_turn = [&](std::size_t group) {
        turn_mode_ = view_.settings.size();
        const float speed = fit_.Get(core::FitKey::SmoothTurn);
        const bool smooth = speed > 0;
        if (smooth) last_turn_speed_ = speed;
        view_.settings.push_back({smooth ? tr("Smooth turn", "Giro contínuo") : tr("Snap turn", "Giro em passos"),
            fit_.Controls().sources[12] == 11 ? tr("Use the left stick to turn. Adjust below.", "Gire com o analógico esquerdo. Ajuste abaixo.") :
            smooth ? tr("Hold the right stick. Adjust the speed below.", "Segure o analógico direito. Ajuste a velocidade.") :
                     tr("Tap the right stick. Adjust the angle below.", "Toque no analógico direito. Ajuste o ângulo."),
            "", smooth, !smooth, group, -1, tr("Snap", "Passos"), tr("Smooth", "Contínuo")});
    };
    if (player_) {
        PlayerRows();
        offer_turn(PlayerGroup(core::FitKey::SmoothTurn));
        ++player_rows_;
        rows_.push_back(core::FitKey::Count);
    } else view_.groups = {{tr("Comfort", "Conforto"), render::PanelSign::View}, {tr("Hands and body", "Mãos e corpo"), render::PanelSign::Body},
                    {tr("Gear", "Equipamento"), render::PanelSign::Gear}, {tr("Picture and text", "Imagem e texto"), render::PanelSign::Picture}};
    for (std::size_t i = 0; i < kFits; ++i) {
        auto key = static_cast<core::FitKey>(i);
        if ((!player_ && (key == core::FitKey::TruckSeat || key == core::FitKey::BoardHeight || key == core::FitKey::MotorcycleSeat)) ||
            key == core::FitKey::OwnRenderScale || key == core::FitKey::Sharpness || key == core::FitKey::BreathPace ||
            (key == core::FitKey::SceneWay && !core::kScenesInDepth)) continue;
        const bool scale = key == core::FitKey::RenderScale;
        if (player_ && scale) {
            if (fsr::Player()) continue;  // fixed for the stereo pair
            // A change of generator is for the next launch. Edit that scale without resizing the current pair.
            if (!fit_.Player().frames) key = core::FitKey::OwnRenderScale;
        } else key = InUse(key);
        if (!player_ && key == core::FitKey::CameraHeight) key = height_.Key();
        const bool experimental = key == core::FitKey::LadderPlacement || key == core::FitKey::AimWeight || key == core::FitKey::BoardLean;
        const auto group = player_ ? PlayerGroup(key) : experimental ? view_.groups.size() + picture_.offered : GroupOf(key);
        rows_.push_back(key);
        const auto copy = FitWords(key, language);
        auto lower = fit_, higher = fit_;
        auto hint = std::string(copy.hint);
        if (key == core::FitKey::CameraHeight && height_.standing_cm) {
            // The measured reference is the animation's, which can stand over the view (foot_eyes.h).
            const int cm = *height_.standing_cm - static_cast<int>(std::lround(FootEyesDrop(height_.standing_cm) * 100));
            hint = tr("Standing ", "Em pé: ") + std::to_string(cm) + tr(" cm. With fit ", " cm. Com ajuste: ") +
                   std::to_string(cm + static_cast<int>(fit_.Get(key))) + " cm.";
        }
        if (player_ && scale) hint = PlayerScaleHint(key);
        if (key == core::FitKey::SmoothTurn)
            hint = tr("Set zero for snap turn. Raise the speed for smooth turn.", "Em zero, giro em passos. Aumente para giro contínuo.");
        auto value = fit_.Value(key);
        if (key == core::FitKey::LadderPlacement) LadderWords(fit_, value, hint);
        else if (language == core::UiLanguage::Portuguese) {
            if (value == "Off") value = "Desligado";
            else if (value == "On") value = "Ligado";
            else if (value == "Important") value = "Importantes";
            else if (value == "All") value = "Todos";
            else if (key == core::FitKey::TipsWhen) value = value == "Never" ? "Nunca" : value == "Always" ? "Sempre" : "Até aprender";
            else if (key == core::FitKey::Tips) value = value == "Small" ? "Pequeno" : "Grande";
            else if (key == core::FitKey::SceneWay) value = value == "Window" ? "Janela" : "Em volta";
            else std::replace(value.begin(), value.end(), '.', ',');
        }
        if (key == core::FitKey::SmoothTurn && !fit_.Get(key)) value = tr("Snap", "Passos");
        if (key == core::FitKey::TipsSeen) {  // one button, while there is a tip to start again
            const bool reset = fit_.Get(key) > 0 || (player_ && fit_.WheelTutorial() > 0);
            view_.settings.push_back({std::string(copy.label), hint, "", false, reset, group, -1, "", tr("Reset", "Reiniciar")});
            continue;
        }
        const auto& range = core::RangeOf(key);
        const bool choice = core::IsChoice(key);
        const float least = range.least;
        view_.settings.push_back({std::string(copy.label), hint, value, fit_.Get(key) > least && lower.Step(key, -1), higher.Step(key, 1), group,
                                  choice || key == core::FitKey::LadderPlacement ? -1 : (std::max(fit_.Get(key), least) - least) / (range.most - least),
                                  choice ? tr("Off", "Desligado") : "", choice ? tr("On", "Ligado") : ""});
        SettingControls(fit_, key, view_.settings.back().label, view_.settings.back().hint);
    }
    const bool portuguese = language == core::UiLanguage::Portuguese;
    view_.settings.push_back({tr("Language", "Idioma"), tr("VR interface and desktop launcher", "Interface de VR e launcher"),
                              tr("English", "Português (BR)"), portuguese, !portuguese, player_ ? PlayerGroup(core::FitKey::SmoothTurn) : kPictureGroup, -1, "English", "Português"});
    if (!player_) {
        offer_turn(GroupOf(core::FitKey::SmoothTurn));  // preserve the established indices of the development controls
        OfferIdeas();
        RefreshPicture();
    } else {
        performance_begin_ = view_.settings.size();  // after all numbered controls
        next_performance_ = 0;
        PerformanceRows();
    }
    if (!player_ && list_) {
        view_.run_title = list_->Title(language);
        for (const auto& item : list_->items) {
            auto& check = view_.checks.emplace_back(render::PanelCheck{item.Text(language), static_cast<int>(item.mark), item.Todo(language), item.Result(language)});
            if (Reviewing()) {
                // Reserve the same second line before and after a click. The buttons stay under the pointer.
                check.text += '\n';
                if (const auto found = review_->at.find(item.id); found != review_->at.end())
                    check.text += tr("This opening ", "Nesta abertura ") + found->second;
                else check.text += item.mark == core::Mark::None ? tr("Unmarked", "Sem marca") : tr("Saved", "Guardado");
            }
            check.art = ArtOf(item.art);
        }
    }
    if (!player_ && rehearsals_ && !kept_list_) {
        view_.rehearsals.emplace_back(tr("Default checklist", "Checklist padrão"));
        for (std::size_t i = 0; i < rehearsals_->plans.size(); ++i) {
            const auto& plan = i + 1 == rehearsal_ ? *list_ : rehearsals_->plans[i].list;
            view_.rehearsals.push_back(plan.Title(language));
        }
        view_.selected_rehearsal = rehearsal_;
    }
    for (const auto& original : core::VrControls()) {
        auto row = ControllerEntry(original, fit_);
        view_.controls.push_back({std::move(row.control), std::move(row.world), std::move(row.menu), ArtOf(row.pictures)});
    }
}

void Panel::SetLanguage(core::UiLanguage language) {
    if (fit_.language() == language) return;
    fit_.SetLanguage(language);
    SetPlayerFit(fit_);
    SaveFit();
    Refresh();
}

// One value of the fit changed: the rest of the mod is given it, the file keeps it and the layout shows it. The eyes are given theirs
// only when the render scale changes, since a new size ends the pair that is being drawn.
void Panel::Changed(core::FitKey key) {
    SetPlayerFit(fit_);
    if (key == RenderScaleKey()) GiveEyes(fit_);
    SaveFit();
    Refresh();
}

// The files are handed to the writer, which keeps the newest text of each: nothing here waits for the disk.
void Panel::SaveFit() {
    if (player_ && keep_fit_) return;
    if (!folder_.empty()) files_.Save(folder_ / "fit.json", fit_.Json());
}

void Panel::SaveList() {
    if (list_ && !list_path_.empty()) files_.Save(list_path_, core::WriteChecklist(*list_));
}

void Panel::Lay(render::PanelTab tab) {
    const std::lock_guard lock(lock_);
    ui_.SetLanguage(fit_.language());
    ui_.Show(tab);
    for (int frame = 0; frame < 2; ++frame) ui_.Frame({}, view_);
    if (tab != render::PanelTab::Settings) return;
    // Every group in turn, with every glyph that a value can take, so that no click makes the picture learn one while the headset
    // waits. Without its name beside it a group is all that is on view.
    for (std::size_t group = 0; group < view_.groups.size(); ++group) {
        auto view = view_;
        view.groups.clear();
        if (group != 1) view.arms.reset();
        std::erase_if(view.settings, [group](const render::PanelSetting& setting) { return setting.group != group; });
        for (const char* value : {"0123456789", "-., cm%°/s"}) {
            for (auto& setting : view.settings) setting.value = value;
            ui_.Frame({}, view);
        }
    }
    if (!player_) LayPicture();
}

void Panel::Open(const core::EyePair& eyes) {
    // A vehicle transition must never repurpose a button under a held trigger.
    // Sample once per opening, keeping the seat in the height row while driving.
    height_ = LastHeight(QpcSeconds());
    recenter_.reset();
    recentered_.reset();
    arms_ = {};
    comparing_ = false;
    alone_.reset();
    Refresh();
    Stand(eyes);
    if (left_) ui_.Show(*left_);
    else ui_.Show(render::PanelTab::Settings);
    ui_.Appear();
    frozen_ = before_;
    // The trigger reaches the game's pad as it is, so the game is given it let go while the panel is open, but for a hand that holds its
    // piece by the trigger alone, which the game would put down.
    for (auto& hand : frozen_) {
        if (!HoldsByTrigger(hand)) hand.trigger = 0;
    }
    open_ = true;
    last_ = 0;
    hovered_.clear();
}

void Panel::Stand(const core::EyePair& eyes) {  // a fresh plane for the whole panel or the strip
    submitted_page_ = 0;
    low_ = comparing_;
    plane_ = core::PanelBefore(eyes, kAway, low_ ? kStripBelow : kBelow, kMetres, kMetres * render::kPanelHeight / render::kPanelWidth);
}

void Panel::Act(const render::PanelAction& action) {
    using Kind = render::PanelAction::Kind;
    tick_ = core::StrongerTick(tick_, kLand);
    if (arms_.active() && action.kind != Kind::MeasureArms) {
        arms_ = {};
        ArmRow();
    }
    switch (action.kind) {
    case Kind::MeasureArms: case Kind::ResetArms:
        ArmAction(action.kind);
        break;
    case Kind::Close:
        open_ = false;
        break;
    case Kind::Recenter:
        recenter_ = core::RecenterRequest{++recenter_id_, height_.Posture()};
        recentered_.reset();
        Refresh();
        break;
    case Kind::Less:
    case Kind::More: {
        if (action.index == turn_mode_) {
            if (fit_.Set(core::FitKey::SmoothTurn, action.kind == Kind::More ? last_turn_speed_ : 0))
                Changed(core::FitKey::SmoothTurn);
            break;
        }
        if (player_ && action.index < player_rows_) {
            PlayerAction(action.index, action.kind == Kind::More);
            break;
        }
        if (action.index == rows_.size()) {
            SetLanguage(action.kind == Kind::More ? core::UiLanguage::Portuguese : core::UiLanguage::English);
            break;
        }
        if (const auto first = view_.settings.size() - ideas_.size(); action.index >= first && action.index < view_.settings.size()) {
            TurnIdea(ideas_[action.index - first], action.kind == Kind::More);
            break;
        }
        if (action.index >= rows_.size()) break;
        const auto key = rows_[action.index];
        if (!(key == core::FitKey::TipsSeen ? fit_.Set(key, 0) : fit_.Step(key, action.kind == Kind::More ? 1 : -1))) break;
        Changed(key);
        if (!player_ && key == RenderScaleKey() && !comparing_) Compare(true, action.index);  // he looks at the picture while he goes on
        break;
    }
    case Kind::Mark:
        if (list_ && action.index < list_->items.size() && action.mark >= 0 && action.mark <= 2) {
            auto& item = list_->items[action.index];
            item.mark = static_cast<core::Mark>(action.mark);
            if (Reviewing()) {
                if (item.mark == core::Mark::None) review_->at.erase(item.id);
                else {
                    SYSTEMTIME now{};
                    GetLocalTime(&now);
                    char stamp[20]{};
                    std::snprintf(stamp, sizeof stamp, "%02u:%02u:%02u", static_cast<unsigned>(now.wHour),
                                  static_cast<unsigned>(now.wMinute), static_cast<unsigned>(now.wSecond));
                    review_->at[item.id] = stamp;
                }
            }
            SaveList();
            Refresh();
        }
        break;
    case Kind::Rehearsal:
        SelectRehearsal(action.index);
        break;
    case Kind::SkipWheel: case Kind::ReplayWheel:
        ChangeWheelTutorial(action.kind == Kind::SkipWheel ? core::WheelTutorial::kDone : core::WheelTutorial::kStart);
        break;
    case Kind::Compare:
    case Kind::Whole:
        Compare(action.kind == Kind::Compare);
        break;
    case Kind::Form:
        if (action.index < kPictureForms.size()) Choose(kPictureForms[action.index]);
        break;
    case Kind::Best:
        best_ = form_;
        saved_ = true;
        RefreshPicture();
        break;
    }
}

bool Panel::Follow(xr::ControllerFrame& controllers, const std::optional<core::EyePair>& eyes, std::string_view seen,
                   std::uint64_t now, bool world, bool touched, bool scene) {
    const std::lock_guard lock(lock_);
    auto& left = controllers.input.left;
    auto& right = controllers.input.right;
    // The trigger and the grips are followed while the panel is shut as well, so one already pulled when it opens is no new pull.
    const bool active = controllers.focused && right.HasInput();
    if (click_.Follow(active && !right.trigger_inactive, right.trigger, kPullOn, kPullOff)) panel_click_ = shown_;
    if (!click_.down && !click_.waiting) panel_click_ = false;
    accept_.Follow(active && !right.primary_inactive, right.primary ? 1.f : 0.f);
    back_.Follow(active && !right.secondary_inactive, right.secondary ? 1.f : 0.f);
    const bool next = right_grip_.Follow(active && !right.squeeze_inactive, right.squeeze, kSqueezeOn, kSqueezeOff);
    const bool prev = left_grip_.Follow(controllers.focused && left.HasInput() && !left.squeeze_inactive, left.squeeze, kSqueezeOn, kSqueezeOff);
    const bool was = shown_;

    const auto press = menu_.Follow(left.menu, touched, seen, now,
                                    {.world = world, .room = RoomShown().has_value(), .can_open = eyes.has_value(), .open = open_, .scene = scene,
                                     .lost = xr::MenuLost(controllers)});
    if (press.panel && open_) open_ = false;
    else if (press.panel && eyes) Open(*eyes);
    left.menu = press.game_down;
    if (welcome_ && !open_ && !was) {  // Menu may have just closed the guide.
        if (!eyes || !worn_since_) worn_since_ = now;
        else if (now - worn_since_ >= 3000) Open(*eyes);
    }
    if (open_ && !was && welcome_) ui_.Show(render::PanelTab::Guide);
    if (open_ && player_ && ProblemChanged()) Refresh();

    if (open_) {
        if (player_) UpdatePerformance(now);
        if (eyes && low_ != comparing_) Stand(*eyes);
        render::PanelInput input;
        const auto& aim = controllers.pose.right.aim;
        const auto at = aim.tracked ? core::PointOn(plane_, aim.pose, render::kPanelWidth, render::kPanelHeight) : std::nullopt;
        if (at && active && right.active && !click_.cancelled && !accept_.cancelled) input.pointer = std::array{at->x, at->y};
        input.click = click_.down;
        input.accept = accept_.down;
        input.back = back_.down;
        if (active && !right.stick_inactive) {
            input.stick_x = right.stick_x;
            input.stick_y = right.stick_y;
        }
        input.tab_step = next - prev;
        input.seconds = last_ ? std::clamp(static_cast<float>(now - last_) / 1000.0f, 0.001f, 0.1f) : 1.0f / 90;
        last_ = now;
        pointer_ = input.pointer;
        ui_.SetLanguage(fit_.language());
        for (const auto& action : ui_.Frame(input, view_)) Act(action);
        if (arms_.active()) ReadArms(controllers, eyes, now);
        const auto hovered = ui_.hovered();
        if (!hovered.empty() && hovered != hovered_) tick_ = core::StrongerTick(tick_, kHover);
        hovered_ = hovered;
    }

    // The frame that closes it is still the panel's. After it the game is given the hands as they were, or at rest, until each
    // control has come back to that: a press that closed it is not the game's while it is still down. The last frame shut is what
    // the next opening keeps, so a panel that opens again before the hand has come back does not let go of a piece either.
    shown_ = open_;
    if (!open_) submitted_page_ = 0;
    if (was && !open_) {
        left_ = ui_.Place();
        if (std::exchange(welcome_, false)) {
            left_.reset();
            fit_.Player().guided = true;
            SetPlayerFit(fit_);
            SaveFit();
        }
        for (std::size_t i = 0; i < withheld_.size(); ++i) {
            withheld_[i] = kAll;
            withheld_[i].trigger = HoldsByTrigger(frozen_[i]) || (i == 1 && panel_click_);
        }
    }
    if (was || open_) {
        Rest(left, frozen_[0]);
        Rest(right, frozen_[1]);
    } else {
        GiveBack(left, frozen_[0], withheld_[0], controllers.focused);
        GiveBack(right, frozen_[1], withheld_[1], controllers.focused);
        before_ = {left, right};
    }
    return open_;
}

std::uint64_t Panel::GivenAt() const {
    const std::lock_guard lock(lock_);
    return menu_.given_at();
}

std::string Panel::Report() const {
    char at[48] = "null";
    if (open_ && pointer_) std::snprintf(at, sizeof at, "[%.1f, %.1f]", static_cast<double>((*pointer_)[0]), static_cast<double>((*pointer_)[1]));
    core::Json list;
    if (list_) {
        list.Add("title", view_.run_title).Add("items", list_->items.size())
            .Add("marked", std::ranges::count_if(list_->items, [](const core::CheckItem& item) { return item.mark != core::Mark::None; }));
    }
    const bool has_rehearsals = rehearsals_ && !kept_list_;
    core::Json selection;
    if (has_rehearsals && rehearsal_) {
        const auto& plan = rehearsals_->plans[rehearsal_ - 1];
        selection.Add("id", plan.id).Add("revision", plan.revision);
        if (Reviewing() && list_) {
            std::string marks = "[";
            for (const auto& item : list_->items) {
                const auto found = review_->at.find(item.id);
                if (found == review_->at.end()) continue;
                if (marks.size() > 1) marks += ',';
                marks += core::Json().Add("id", item.id).Add("mark", core::MarkName(item.mark)).Add("at", found->second).Text();
            }
            selection.Raw("opening_marks", marks + "]");
        }
    }
    const auto height = open_ ? height_ : LastHeight(QpcSeconds());
    return core::Json().Add("ok", true).Add("open", open_).Add("tab", kTabs[static_cast<int>(ui_.tab())]).Add("comparing", open_ && comparing_).Add("form_told", FormTold())
        .Add("performance_told", PerformanceTold())
        .Add("temporary_list", kept_list_.has_value())
        .Add("rehearsals", has_rehearsals ? rehearsals_->plans.size() : 0)
        .Raw("rehearsal", has_rehearsals && rehearsal_ ? selection.Text() : "null")
        .Add("hovered", open_ ? ui_.hovered() : std::string()).Raw("pointer", at).Add("frames", drawn_.load())
        .Add("height_control", core::RangeOf(height.Key()).key).Add("recenter_note", open_ ? view_.recenter_note : std::string())
        .Add("arms_note", open_ && view_.arms ? view_.arms->hint : std::string())
        .Raw("standing_cm", height.standing_cm ? std::to_string(*height.standing_cm) : "null")
        .Add("language", core::LanguageCode(fit_.language()))
        .Raw("fit", FitText(fit_)).Raw("list", list_ ? list.Text() : "null").Text();
}

// The middle of the part of an item that can be seen, in the session's space.
std::string Panel::Where(std::string_view name) const {
    if (!open_) return Refused("the panel is closed");
    std::string setting;
    if (name == "language.less" || name == "language.more" || name == "turn_mode.less" || name == "turn_mode.more") {
        const auto index = name.starts_with("turn_mode.") ? turn_mode_ : rows_.size();
        setting = "setting." + std::to_string(index) + std::string(name.substr(name.find('.')));
        name = setting;
    }
    if (name.starts_with("idea.") || name.starts_with("own.")) {
        const auto idea = std::ranges::find_if(ideas_, [&](core::Idea each) { return name.substr(0, name.rfind('.')) == core::kIdeas[static_cast<std::size_t>(each)].name; });
        if (idea == ideas_.end()) return Refused(std::string(name) + " has no row");
        setting = "setting." + std::to_string(view_.settings.size() - static_cast<std::size_t>(ideas_.end() - idea)) + std::string(name.substr(name.rfind('.')));
        name = setting;
    }
    // A row of the fit by its name in the file, such as scene_way.more.
    const auto fits = std::span(rows_).subspan(player_rows_);
    const auto key = std::ranges::find(fits, name.substr(0, name.rfind('.')), [](core::FitKey each) { return core::RangeOf(each).key; });
    if (key != fits.end()) {
        setting = "setting." + std::to_string(player_rows_ + static_cast<std::size_t>(key - fits.begin())) + std::string(name.substr(std::min(name.rfind('.'), name.size())));
        name = setting;
    }
    const auto rect = ui_.Rect(name);
    if (!rect) return Refused(std::string(name) + " is not on view");
    const auto at = core::PlaceOn(plane_, (*rect)[0] + (*rect)[2] / 2, (*rect)[1] + (*rect)[3] / 2, render::kPanelWidth, render::kPanelHeight);
    char text[96];
    std::snprintf(text, sizeof text, "[%.4f, %.4f, %.4f]", static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z));
    return core::Json().Add("ok", true).Add("name", name).Add("full", ui_.FullyVisible(name)).Raw("at", text).Text();
}

// The file of a `panel list`, read and parsed on the thread that was asked, before anything is locked. A path must be whole, so
// that where it lies never depends on the folder the game runs in, and its file must be named checklist.json.
ListRead Panel::ReadList(std::string_view request) {
    ListRead read;
    Next(request);  // "panel"
    if (Next(request) != "list") return read;
    read.asked = true;
    while (request.starts_with(' ')) request.remove_prefix(1);
    if (request == "restore") {
        read.restore = true;
        return read;
    }
    if (request.starts_with("rehearsals ")) {
        Next(request);
        while (request.starts_with(' ')) request.remove_prefix(1);
        if (request.size() >= 2 && request.front() == '"' && request.back() == '"') request = request.substr(1, request.size() - 2);
        const auto path = std::filesystem::path(std::u8string(request.begin(), request.end()));
        read.catalog = ReadRehearsalCatalog(path, read.why);
        return read;
    }
    if (request.starts_with("temporary ")) {
        read.temporary = true;
        Next(request);
        while (request.starts_with(' ')) request.remove_prefix(1);
    }
    if (request.size() >= 2 && request.front() == '"' && request.back() == '"') request = request.substr(1, request.size() - 2);
    if (request.empty()) {
        read.why = "panel list PATH";
        return read;
    }
    read.path = std::filesystem::path(std::u8string(request.begin(), request.end()));
    if (!read.path.is_absolute()) {
        read.why = "panel list needs the whole path, from the drive: " + std::string(request);
        return read;
    }
    // The marks are written back to this file, so a path can never aim them at another: only a list by this name is taken.
    if (read.path.filename() != "checklist.json") {
        read.why = "panel list takes only a file named checklist.json, in any folder: " + std::string(request);
        return read;
    }
    const auto text = ReadFile(read.path);
    if (!text) {
        read.why = "cannot read " + std::string(request);
        return read;
    }
    read.list = core::ReadChecklist(*text, read.why);
    return read;
}

// Another list for this run, once it is read: the marks go to its file from now on.
std::string Panel::Use(ListRead read) {
    if (!read.asked) return Refused("the list was not read");
    if (!read.restore && !read.list && !read.catalog) return Refused(read.why);
    const std::lock_guard lock(lock_);
    if (read.restore) {
        if (!kept_list_) return Refused("there is no temporary checklist");
        list_ = std::move(kept_list_->list);
        list_path_ = std::move(kept_list_->path);
        kept_list_.reset();
        Refresh();
        return core::Json().Add("ok", true).Text();
    }
    if (kept_list_) return Refused("restore the temporary checklist first");
    if (read.catalog) {
        if (rehearsals_) return Refused("the rehearsal catalog is already active");
        InstallRehearsals(std::move(*read.catalog));
        return core::Json().Add("ok", true).Text();
    }
    if (read.temporary) {
        if (read.path == list_path_) return Refused("the temporary checklist needs a separate file");
        kept_list_ = KeptList{std::move(list_path_), std::move(list_)};
    } else {
        review_.reset();
        rehearsals_.reset();
        rehearsal_ = 0;
        ordinary_ = {};
    }
    list_ = std::move(read.list);
    list_path_ = std::move(read.path);
    Refresh();
    return core::Json().Add("ok", true).Add("items", list_->items.size()).Text();
}

void Panel::InstallRehearsals(RehearsalCatalog catalog) {
    rehearsals_ = std::move(catalog);
    if (rehearsals_->selected) SelectRehearsal(*rehearsals_->selected + 1);
    else Refresh();
}

bool Panel::SelectRehearsal(std::size_t selection) {
    if (!rehearsals_ || kept_list_ || selection > rehearsals_->plans.size()) return false;
    if (selection == rehearsal_) return true;
    if (rehearsal_) rehearsals_->plans[rehearsal_ - 1].list = std::move(*list_);
    else ordinary_ = {std::move(list_path_), std::move(list_)};
    rehearsal_ = selection;
    if (rehearsal_) {
        auto& plan = rehearsals_->plans[rehearsal_ - 1];
        list_path_ = plan.path;
        list_ = std::move(plan.list);
    } else {
        list_path_ = std::move(ordinary_.path);
        list_ = std::move(ordinary_.list);
    }
    Refresh();
    return true;
}

std::string Panel::Set(std::string_view key, std::string_view value) {
    if (key == "ui_language") {
        if (value != "0" && value != "1") return Refused("ui_language expects 0 or 1");
        SetLanguage(value == "1" ? core::UiLanguage::Portuguese : core::UiLanguage::English);
        return core::Json().Add("ok", true).Add("language", core::LanguageCode(fit_.language())).Text();
    }
    for (std::size_t i = 0; i < kFits; ++i) {
        if (core::RangeOf(static_cast<core::FitKey>(i)).key != key) continue;
        const auto each = InUse(static_cast<core::FitKey>(i));
        double number = 0;
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(number)) {
            return Refused("not a number: " + std::string(value));
        }
        if (fit_.Set(each, static_cast<float>(number))) Changed(each);
        return core::Json().Add("ok", true).Raw("fit", FitText(fit_)).Text();
    }
    return Refused("no fit value " + std::string(key));
}

std::string Panel::Command(std::string_view request, ListRead read) {
    Next(request);  // "panel"
    const auto verb = Next(request);
    while (request.starts_with(' ')) request.remove_prefix(1);
    if (verb == "list") return Use(std::move(read));
    const std::lock_guard lock(lock_);
    if (verb.empty()) return Report();
    if (verb == "rehearsal") {
        const auto name = Next(request);
        if (!rehearsals_ || name.empty() || !Next(request).empty()) return Refused("no rehearsal selected");
        const auto& plans = rehearsals_->plans;
        const auto found = std::ranges::find(plans, name, &RehearsalPlan::id);
        if (name != "default" && found == plans.end()) return Refused("no such ready rehearsal");
        const auto selected = name == "default" ? 0 : static_cast<std::size_t>(found - plans.begin()) + 1;
        return SelectRehearsal(selected) ? core::Json().Add("ok", true).Text() : Refused("the rehearsal could not be selected");
    }
    if (verb == "where") {
        const auto name = Next(request);
        return name.empty() || !Next(request).empty() ? Refused("panel where NAME") : Where(name);
    }
    if (verb == "close") {
        open_ = false;
        return core::Json().Add("ok", true).Text();
    }
    if (verb == "set") {
        const auto key = Next(request), value = Next(request);
        return key.empty() || value.empty() || !Next(request).empty() ? Refused("panel set KEY VALUE") : Set(key, value);
    }
    return Refused("panel, panel where NAME, panel list PATH, panel close or panel set KEY VALUE");
}

}  // namespace ds2
