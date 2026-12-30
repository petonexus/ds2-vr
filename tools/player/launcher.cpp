#include "app.h"

#include <windows.h>
#include <utility>

#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

#include "core/json.h"
#include "core/json_read.h"
#include "ds2/panel_copy.h"
#include "loader/fault_files.h"
#include "loader/log.h"
#include "loader/player_measure.h"
#include "loader/player_report.h"
#include "loader/player_history.h"

namespace player {
namespace {

using Key = core::FitKey;
using Error = std::runtime_error;
constexpr Key kFields[] = {
    Key::CameraHeight, Key::TurnDegrees, Key::SmoothTurn, Key::BoardHeight, Key::TruckSeat, Key::MotorcycleSeat, Key::VehicleVisor,
    Key::SceneWay, Key::RoomEyes, Key::TipsWhen, Key::Tips, Key::CrouchDepth, Key::ShouldersLower, Key::Vibration, Key::WristAlways,
    Key::WatchBuzz, Key::PunchOnB, Key::GlovesOnly, Key::MagazineOnB, Key::AutoReload, Key::PhysicalReload, Key::ImmersiveGrenades,
    Key::ThrowStrength, Key::ImmersiveClimbing, Key::ClimbWithBoth, Key::LeanLight, Key::SoonerHands, Key::GameNotices,
    Key::SubtitleDistance, Key::SubtitleBelow, Key::RunPace, Key::FpsOverlay
};

std::string Fields(const core::Fit& fit) {
    std::string out = "[";
    for (const auto key : kFields) {
        const auto& range = core::RangeOf(key);
        const auto words = ds2::FitWords(key, fit.language());
        std::string label(words.label), hint(words.hint);
        ds2::SettingControls(fit, key, label, hint);
        if (out.size() > 1) out += ",";
        out += core::Json().Add("key", range.key).Add("label", label).Add("hint", hint)
            .Add("min", range.least).Add("max", range.most).Add("step", range.step).Add("unit", range.unit)
            .Add("value", fit.Get(key)).Add("toggle", core::IsChoice(key)).Text();
    }
    return out + "]";
}

// The preview and the write use exactly this list. Never copy a whole profile or accept values from the page.
struct Preference {
    Key key;
    float value;
};
constexpr Preference kImmersive[]{
    {Key::SceneWay, 2}, {Key::AutoReload, 0}, {Key::MagazineOnB, 1}, {Key::PhysicalReload, 1},
    {Key::ImmersiveGrenades, 1}, {Key::ImmersiveClimbing, 1}
};
constexpr Preference kComfort[]{
    {Key::SceneWay, 1}, {Key::WristAlways, 1}, {Key::WatchBuzz, 1}, {Key::TipsWhen, 1}, {Key::ImmersiveClimbing, 0}
};

std::string Preview(std::span<const Preference> preset) {
    core::Json fields;
    for (const auto& [key, value] : preset) fields.Add(core::RangeOf(key).key, value);
    return fields.Text();
}

void ApplySelected(core::Fit& fit, std::string_view name, const core::JsonValue* keys) {
    std::span<const Preference> preset;
    if (name == "immersive") preset = kImmersive;
    else if (name == "comfort") preset = kComfort;
    else throw Error("choice");
    if (!keys || !keys->IsArray() || keys->items.empty() || keys->items.size() > preset.size()) throw Error("choice");
    for (const auto& field : keys->items) {
        const auto match = std::ranges::find_if(preset, [&](const auto& row) {
            return field.IsString() && field.text == core::RangeOf(row.key).key;
        });
        // Set also rejects a duplicate or a setting that was not a change in the preview.
        if (match == preset.end() || !fit.Set(match->key, match->value)) throw Error("choice");
    }
}

bool FrameConflict(std::string_view external, int mode) {
    return mode == 0 && external == "enabled";
}

bool FrameWarning(std::string_view external, int mode) {
    // OpenXR can load an implicit layer even when the per-game profile declines to generate frames.
    return mode == 0 && (external == "registered" || external == "disabled");
}

bool HasProgress(SaveData saves) {
    return saves == SaveData::Present || saves == SaveData::Mixed;
}

bool LocalGameFolder(const fs::path& path) try {
    RequireLocal(path);
    return true;
} catch (const std::exception&) {
    return false;
}

bool Yes(const core::JsonValue& request, std::string_view field) {
    const auto* value = request.Find(field);
    return value && value->IsBool() && value->yes;
}

int Number(const core::JsonValue& request, const char* field, int last) {
    const auto* value = request.Find(field);
    if (!value || !value->IsNumber() || value->number < 0 || value->number > last || value->number != std::trunc(value->number))
        throw Error("choice");
    return static_cast<int>(value->number);
}

std::string Text(const core::JsonValue& request, std::string_view field) {
    const auto* value = request.Find(field);
    if (!value || !value->IsString()) throw Error("choice");
    return value->text;
}

constexpr auto kCalibration = "player-calibration.json";
constexpr auto kResult = "player-measure-result.json";

bool GeForce(const Card& card) {
    return card.nvidia && !card.amd && card.name.find("GeForce") != std::string::npos;
}

// Bind the comparison to its launch and picture. Learning a tip in the game must not invalidate a measurement.
std::string Setup(const Card& card, core::Fit& fit, std::string_view issued) {
    const auto& options = fit.Player();
    core::Json setup;
    if (options.ultra) setup.Raw("graphics", options.GraphicsJson());
    if (options.quad80) setup.Add("quad80", true);
    return setup.Add("issued", issued).Add("card", card.name).Add("mb", card.mb)
        .Add("quality", options.quality).Add("frames", options.frames).Add("picture", options.picture)
        .Add("triple", options.triple72).Add("scale", fit.Get(Key::OwnRenderScale)).Text();
}

std::string Decision(std::string_view state, std::string_view id) {
    return core::Json().Add("state", state).Add("id", id).Text();
}

struct Advice {
    std::string_view state = "none";
    std::string id;
    int scale = 0;
    bool triple = false;
};

bool UniqueFields(const core::JsonValue& object) {
    for (const auto& [key, value] : object.members) if (object.Find(key) != &value) return false;
    return object.IsObject();
}

Advice Suggestion(const fs::path& home, const Card& card, core::Fit& fit, std::string_view status, bool simulator) try {
    if (simulator || !GeForce(card) || fit.Player().frames != 0) return {};
    std::string error;
    const auto report = core::ReadJson(status, error);
    if (!report || !UniqueFields(*report) || Text(*report, "phase") != "complete" || !Text(*report, "why").empty() ||
        Number(*report, "seconds", 170) != 170) return {};
    const auto* simulated = report->Find("simulator");
    const auto* result = report->Find("result");
    if (!simulated || !simulated->IsBool() || simulated->yes || !result || !UniqueFields(*result) || !Yes(*result, "comparable"))
        return {};
    const auto scale = Number(*result, "scale", 100), hz = Number(*result, "hz", 152);
    const auto* triple = result->Find("triple72");
    if ((scale != 80 && scale != 100) || hz < 70 || !triple || !triple->IsBool() ||
        (triple->yes && (scale != 80 || hz != 72))) return {};
    for (const auto* key : {"low_pairs", "high_pairs"}) {
        const auto* rate = result->Find(key);
        if (!rate || !rate->IsNumber() || !(rate->number >= 0 && rate->number <= 300)) return {};
    }
    const auto path = home / kResult;
    if (Read(path, 4096) != status) return {};
    const auto id = Revision(path);
    if (id == "absent" || Read(path, 4096) != status) return {};
    const auto saved = Read(home / kCalibration, 4096);
    for (const auto* decision : {"applied", "kept"}) if (saved == Decision(decision, id)) return {decision, id};
    const auto issued = Text(*result, "issued");
    constexpr std::string_view pictures[]{"sharp", "whole", "one_eye"};
    const auto picture = fit.Player().picture;
    if (issued.empty() || issued.find_first_not_of("0123456789") != issued.npos || saved != Setup(card, fit, issued) ||
        picture < 0 || picture > 2 || Text(*result, "picture") != pictures[picture] ||
        Number(*result, "base_scale", 100) != fit.Get(Key::OwnRenderScale)) return {};
    return {"ready", id, scale, triple->yes};
} catch (const std::exception&) {
    // An old or unreadable report must never prevent installation or ordinary play.
    return {};
}

std::optional<std::string> FaultReceipt(const fs::path& home) try {
    auto receipt = Read(home / "fault-seen.txt", 64);
    if (receipt.empty() || ds2vr::fault_files::Named(std::wstring(receipt.begin(), receipt.end()))) return receipt;
    return {};
} catch (const std::exception&) {
    return {};
}

}  // namespace

App::App(Files files, Card card, std::function<std::uint64_t()> clock)
    : files_(std::move(files)), card_(std::move(card)), clock_(std::move(clock)) {
    if (!clock_) clock_ = [] { return GetTickCount64(); };
    if (!files_.game.empty()) return;
    RequireLocal(files_.home);
    try {
        const auto saved = Read(files_.home / "game-path.txt", 32767);
        if (!saved.empty()) {
            const auto chosen = DecodePath(saved);
            // A different but valid installation stays visible. The normal Steam-location check still applies.
            if (LocalGameFolder(chosen) && Regular(chosen / files_.executable)) {
                files_.game = chosen;
                return;
            }
            path_recovered_ = true;
        }
    } catch (const std::exception&) {
        // The cached location is optional. A blocked file must not prevent opening the recovery UI.
        path_recovered_ = true;
    }
    files_.game = SteamGame().game;
}

core::Fit App::Profile(std::string* revision, bool* legacy) const {
    const auto path = files_.home / "fit.json";
    core::Fit fit;
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE) fit.SetLanguage(core::UiLanguage::Portuguese);
    try {
        const auto before = Revision(path);
        if (before == "absent" && (card_.nvidia || card_.amd) && card_.mb && card_.mb <= 12 * 1024) {
            // A saved profile always wins, including one from an earlier Player.
            auto& options = fit.Player();
            options.ultra = options.triple72 = options.quad80 = true;
            options.quality = 0;
            options.preferred_hz = 72;
            fit.Set(Key::OwnRenderScale, 80);
        } else if (before != "absent") {
            const auto raw = Read(path);
            const auto parsed = core::Fit::FromJson(raw);
            if (!parsed || before != Revision(path)) throw Error("profile");
            fit = *parsed;
            // The game can already map an old generator to stereo while the file still needs a one-time notice.
            if (legacy) {
                std::string error;
                const auto root = core::ReadJson(raw, error);
                const auto* frames = root ? root->Find("player_frames") : nullptr;
                *legacy = frames && frames->IsNumber() && (frames->number == 2 || frames->number == 3);
            }
            if (fit.Player().frames > 1) fit.Player().frames = 1;
        }
        if (revision) *revision = before;
    } catch (const std::exception&) {
        // Keep removal and support accessible. An unreadable profile has no revision that can be saved.
        if (revision) revision->clear();
    }
    return fit;
}

Last App::Activity::Session(const fs::path& home) const {
    if (!running && !opening) return LastSession(home);
    if (!detected || started.empty()) return {};
    return LastSession(home, started);
}

App::Activity App::CheckActivity() {
    const auto phase = LaunchState(files_.home, clock_());
    const bool opening = phase == LaunchPhase::Requested;
    // A conservative lock is not a positive match. Keep the observed path and PID out of JSON and logs.
    const bool running = files_.running();
    std::string started;
    const auto image = running && !files_.game.empty() ? RunningImage(started) : fs::path{};
    const bool detected = !image.empty() && _wcsicmp(image.filename().c_str(), files_.executable.c_str()) == 0 &&
                          SameFolder(image.parent_path(), files_.game) && Regular(files_.game / files_.executable);
    // A timeout belongs only to the instance that issued the request. Observing a short-lived game
    // does not release the shared handoff lock or prove that the headset entered VR.
    if (!measure_page_.empty() && launch_watch_ == LaunchWatch::Observed && !running) measure_game_closed_ = true;
    if (detected) launch_watch_ = opening ? LaunchWatch::Observed : LaunchWatch::Idle;
    else if (phase == LaunchPhase::Idle) {
        if (launch_watch_ == LaunchWatch::Pending) launch_watch_ = LaunchWatch::TimedOut;
        if (launch_watch_ == LaunchWatch::Observed) launch_watch_ = LaunchWatch::Idle;
    } else if (opening && launch_watch_ == LaunchWatch::TimedOut) launch_watch_ = LaunchWatch::Idle;
    return {running, detected, opening, phase == LaunchPhase::Unavailable, launch_watch_ == LaunchWatch::TimedOut,
            opening && !running && launch_watch_ == LaunchWatch::Observed, std::move(started)};
}

std::string App::State(std::optional<SaveData> copied, bool confirm_install) {
    const auto& home = files_.home;
    std::string revision;
    bool legacy = false;
    auto fit = Profile(&revision, &legacy);
    const auto& options = fit.Player();
    const auto external = ExternalOfxr(files_);
    bool record_unavailable = false;
    const auto recording = ds2vr::RecordMode(home, false, &record_unavailable);
    const auto fault = ds2vr::LastPlayerFault(home).filename().string();
    const auto receipt = FaultReceipt(home);
    const bool notice = !fault.empty() && (!receipt || fault != *receipt);
    const auto shown = notice ? fault : std::string{};
    if (shown != shown_fault_ || receipt != shown_receipt_) {
        shown_fault_ = shown;
        shown_receipt_ = receipt;
        ++fault_revision_;
    }
    const auto steam = SteamGame();
    const bool registered = SameFolder(files_.game, steam.game);
    const auto saves = files_.Saves();
    const bool no_progress = saves == SaveData::Empty || saves == SaveData::Metadata;
    const bool first = no_progress && registered && steam.fresh;
    const auto activity = CheckActivity();
    const auto last = activity.Session(home);
    const bool local = registered || LocalGameFolder(files_.game);
    const auto installed = local ? files_.State() : Installation{};
    if (confirm_install && installed.kind != Installed::Ours) throw Error("verify-install");
    std::string version;
    try {
        if (local) version = files_.GameVersion();
    } catch (const std::runtime_error&) {
        // A locked executable in an old library must not strand the page before Choose folder.
        // Keep the selected path visible and all read errors on the Steam installation intact.
        if (registered) throw;
    }
    const auto measure = ds2vr::PlayerMeasureStatus(home, activity.running, activity.opening && !activity.ended, clock_());
    const bool simulator = Simulator();
    const auto advice = revision.empty() ? Advice{} : Suggestion(home, card_, fit, measure, simulator);
    return core::Json().Add("ok", true).Add("language", core::LanguageCode(fit.language()))
        .Add("game", ds2vr::Utf8(files_.game.wstring())).Add("supported", files_.builds.front().version)
        .Add("game_revision", std::to_string(game_revision_))
        .Add("version", version).Add("registered", registered).Add("installed", static_cast<int>(installed.kind))
        .Add("previous_build", installed.previous_build)
        .Add("path_recovered", path_recovered_ || (!local && !files_.game.empty()))
        .Add("running", activity.running).Add("game_detected", activity.detected)
        .Add("opening", activity.opening).Add("launch_unavailable", activity.unavailable)
        .Add("launch_timeout", activity.timeout).Add("launch_ended", activity.ended)
        .Raw("measure", measure).Raw("advice", Decision(advice.state, advice.id))
        .Add("measure_save", HasProgress(saves)).Add("measure_simulator", simulator).Add("geforce", GeForce(card_))
        .Add("revision", revision).Add("legacy_ofxr", legacy).Add("external_ofxr", external)
        .Add("card", card_.name).Add("mb", card_.mb).Add("nvidia", card_.nvidia).Add("amd", card_.amd).Add("runtime", Runtime())
        .Add("dlss", local && card_.nvidia ? Dlss(files_.game) : "").Add("hz", last.hz).Add("controllers", last.controllers)
        .Add("eye_width", last.eye_width).Add("eye_height", last.eye_height)
        .Add("drawn_width", last.drawn_width).Add("drawn_height", last.drawn_height)
        .Add("last_pico_limit", last.pico_limit).Add("last_native_input", last.native_input)
        .Add("session_recorded", last.recorded).Add("fault", notice)
        .Raw("stereo_issue", last.stereo.Json())
        .Add("fault_id", notice ? std::to_string(fault_revision_) : "")
        .Add("saves", HasProgress(saves) || first).Add("empty_saves", first && saves == SaveData::Empty)
        .Add("missing_documents", files_.saves.empty())
        .Add("mixed_profiles", saves == SaveData::Mixed || copied == SaveData::Mixed)
        .Add("metadata_only", saves == SaveData::Metadata).Add("unverified_saves", saves == SaveData::Unverified || (no_progress && !first))
        .Raw("backed_up", copied ? (*copied == SaveData::Empty ? "false" : "true") : "null")
        .Add("copied_metadata_only", copied == SaveData::Metadata)
        .Add("record_unavailable", record_unavailable)
        .Add("record", recording != 0).Add("always", recording == 2).Add("picture", options.picture).Add("quality", options.quality)
        .Add("frames", options.frames).Add("frame_conflict", FrameConflict(external, options.frames))
        .Add("frame_warning", FrameWarning(external, options.frames)).Add("triple", options.triple72)
        .Add("preferred_hz", options.preferred_hz).Add("quad80", options.quad80)
        .Add("vr_controller_compatibility", options.vr_controller_compatibility)
        .Add("menu_button", static_cast<int>(fit.MenuBinding()))
        .Add("control_inputs", last.control_inputs)
        .Add("control_profile", options.controls.profile).Raw("control_map", options.controls.Json())
        .Raw("control_other", options.other_controls.Json())
        .Add("ultra", options.ultra).Raw("graphics", options.GraphicsJson())
        .Add("own_scale", fit.Get(Key::OwnRenderScale)).Add("other_scale", fit.Get(Key::RenderScale))
        .Raw("presets", core::Json().Raw("immersive", Preview(kImmersive)).Raw("comfort", Preview(kComfort)).Text())
        .Raw("fields", Fields(fit)).Text();
}

std::string App::Action(std::string_view body, const Progress& progress) try {
    std::string error;
    const auto request = core::ReadJson(body, error);
    if (!request || !request->IsObject()) throw Error("choice");
    const auto action = Text(*request, "action");
    const auto home = files_.home;
    if (action == "state") return State();
    if (action == "controls") return Controls(Profile());
    if (action == "busy") {
        const auto activity = CheckActivity();
        const auto last = activity.Session(home);
        bool unavailable = false;
        const auto recording = ds2vr::RecordMode(home, false, &unavailable);
        return core::Json().Add("ok", true).Add("running", activity.running).Add("game_detected", activity.detected)
            .Add("hz", last.hz).Raw("stereo_issue", last.stereo.Json()).Add("last_native_input", last.native_input)
            .Add("opening", activity.opening).Add("launch_unavailable", activity.unavailable)
            .Add("launch_timeout", activity.timeout).Add("launch_ended", activity.ended)
            .Add("record_unavailable", unavailable).Add("record", recording != 0).Add("always", recording == 2)
            .Raw("measure", ds2vr::PlayerMeasureStatus(home, activity.running, activity.opening && !activity.ended, clock_())).Text();
    }
    if (action == "report") {
        const auto description = Text(*request, "description");
        fs::path destination;
        try {
            destination = Desktop();
            files_.CheckReportFolder(destination);
        } catch (const std::exception&) {
            throw Error("report-folder");
        }
        try {
            const auto file = ds2vr::PlayerReport(home, destination, {description, Yes(*request, "hands"), Yes(*request, "memory")});
            return core::Json().Add("ok", true).Add("file", ds2vr::Utf8(file.filename().wstring())).Text();
        } catch (const std::exception&) {
            throw Error("report-write");
        }
    }
    const bool start = action == "install" || action == "play" || action == "prepare" || action == "measure";
    if (start) progress("check");
    const ActionLock lock(home);
    if (action == "measure-cancel" || action == "measure-pulse") {
        const bool cancel = action == "measure-cancel";
        if (measure_page_.empty() || Text(*request, "page") != measure_page_) throw Error("measure-ended");
        // Only the owning page, under the action lock, can withdraw its unclaimed request.
        if (!cancel && (measure_game_closed_ || (launch_watch_ == LaunchWatch::Observed && !files_.running()))) {
            ds2vr::EndQueuedPlayerMeasure(home, measure_issued_);
            measure_page_.clear();
            throw Error("measure-ended");
        }
        if (!ds2vr::UpdatePlayerMeasure(home, measure_issued_, clock_(), cancel))
            throw Error(cancel ? "measure-cancel-failed" : "measure-ended");
        if (!cancel) return R"({"ok":true})";
        measure_page_.clear();
        return State();
    }
    if (action == "ack") {
        const auto id = Text(*request, "fault_id");
        if (!shown_fault_.empty() && id == std::to_string(fault_revision_)) {
            const auto receipt = FaultReceipt(home);
            if (!receipt) throw Error("write");
            // Another launcher can acknowledge a newer fault while this notice is on screen.
            if (receipt == shown_receipt_) Save(home / "fault-seen.txt", shown_fault_);
        }
        return State();
    }
    if (files_.running()) throw Error("running");
    const auto launch = LaunchState(home, clock_());
    if (launch == LaunchPhase::Requested) throw Error("opening");
    if (launch == LaunchPhase::Unavailable) throw Error("launch-state");
    if (start || action == "remove") {
        // A second tab can select a new Steam installation between display and confirmation.
        const auto* seen = request->Find("game_revision");
        if (!seen || !seen->IsString() || seen->text != std::to_string(game_revision_) || !UniqueFields(*request))
            throw Error("game-changed");
    }
    if (card_.amd && action == "measure") throw Error("choice");
    if (action == "measure-apply" || action == "measure-keep") {
        std::string revision;
        auto fit = Profile(&revision);
        if (revision.empty()) throw Error("profile");
        if (revision != Text(*request, "revision")) throw Error("changedfit");
        const auto advice = Suggestion(home, card_, fit, ds2vr::PlayerMeasureStatus(home, false, false, clock_()), Simulator());
        if (advice.state != "ready" || advice.id != Text(*request, "id") || advice.id != Revision(home / kResult))
            throw Error("measure-stale");
        if (files_.running()) throw Error("running");
        if (revision != Revision(home / "fit.json")) throw Error("changedfit");
        if (action == "measure-keep") {
            Save(home / kCalibration, Decision("kept", advice.id));
        } else {
            fit.Set(Key::OwnRenderScale, static_cast<float>(advice.scale));
            if (advice.triple) fit.Player().triple72 = true;
            Save(home / "fit.json", fit.Json());
            try { Save(home / kCalibration, Decision("applied", advice.id)); }
            catch (const std::exception&) { throw Error("measure-receipt"); }
        }
    } else if (action == "browse") {
        if (const auto folder = ChooseFolder(); !folder.empty()) {
            if (!SameFolder(folder, SteamGame().game)) throw Error("steam-location");
            Save(home / "game-path.txt", ds2vr::Utf8(folder.wstring()));
            if (files_.game.native() != folder.native()) ++game_revision_;
            files_.game = folder;
            launch_watch_ = LaunchWatch::Idle;
            path_recovered_ = false;
        }
    } else if (action == "migrate" || action == "preset") {
        std::string revision;
        bool legacy = false;
        auto fit = Profile(&revision, &legacy);
        if (revision.empty()) throw Error("profile");
        if (revision != Text(*request, "revision")) throw Error("changedfit");
        if (action == "preset") {
            if (legacy) throw Error("choice");
            ApplySelected(fit, Text(*request, "preset"), request->Find("keys"));
        } else if (!legacy || fit.Player().frames != 1) throw Error("choice");
        if (files_.running()) throw Error("running");
        if (revision != Revision(home / "fit.json")) throw Error("changedfit");
        Save(home / "fit.json", fit.Json());
    } else if (start) {
        const auto steam = SteamGame();
        if (!SameFolder(files_.game, steam.game)) throw Error("steam-location");
        const bool installing = action == "install";
        const auto page = action == "measure" ? Text(*request, "page") : std::string{};
        if (action == "measure" && (page.size() != 32 || page.find_first_not_of("0123456789abcdef") != page.npos))
            throw Error("choice");
        core::Fit calibration;
        const auto check_launch = [&] {
            if (installing) return;
            std::string revision;
            auto profile = Profile(&revision);
            if (FrameConflict(ExternalOfxr(files_), profile.Player().frames)) throw Error("external-frames");
            // A different window or the VR menu may have changed the setting since this page was drawn.
            const unsigned expected = request->Find("expected_record") ? Number(*request, "expected_record", 2) : 0;
            bool unavailable = false;
            if (ds2vr::RecordMode(home, false, &unavailable) != expected || unavailable) throw Error("changedrecord");
            if (action == "measure" || request->Find("revision")) {
                if (revision.empty()) throw Error("profile");
                if (revision != Text(*request, "revision")) throw Error("changedfit");
            }
            if (action == "measure") {
                if (!GeForce(card_) || profile.Player().frames != 0) throw Error("measure-mode");
                if (Simulator()) throw Error("measure-simulator");
                calibration = profile;
            }
        };
        check_launch();
        if (!installing && !Runtime()) throw Error("runtime");
        const auto saves = files_.Saves();
        if (saves == SaveData::Unavailable) throw Error("saves-unavailable");
        if (saves == SaveData::Unverified || (!HasProgress(saves) && !steam.fresh)) throw Error("saves-unverified");
        if (action == "measure" && !HasProgress(saves)) throw Error("measure-save");
        if (!installing && saves == SaveData::Mixed && Yes(*request, "mixed_profiles_hidden")) throw Error("mixed-profiles");
        const auto verify = [&] {
            const auto current = SteamGame();
            if (!SameFolder(files_.game, current.game)) throw Error("steam-location");
            if (!HasProgress(saves) && !current.fresh) throw Error("changed");
            check_launch();
            // A first install can go straight to Steam without an explicit Settings save.
            // Publish the preset once, never replacing a profile created by another window.
            std::string revision;
            auto initial = Profile(&revision);
            if (revision == "absent" && initial.Player().ultra) {
                if (files_.running()) throw Error("running");
                Save(home / "fit.json", initial.Json(), false);
            }
        };
        if (installing) files_.Install(saves, verify, progress);
        else files_.Play(saves, verify, [&] {
            const auto now = clock_();
            MarkLaunch(home, now);
            try {
                if (action == "measure") {
                    if (!ds2vr::RequestPlayerMeasure(home, now)) throw Error("measure-request");
                    Save(home / kCalibration, Setup(card_, calibration, std::to_string(now)));
                    measure_page_ = page;
                    measure_issued_ = now;
                    measure_game_closed_ = false;
                } else ds2vr::CancelPlayerMeasure(home);
                StartSteam(files_.game, !HasProgress(saves));
                launch_watch_ = LaunchWatch::Pending;
            } catch (...) {
                measure_page_.clear();
                ds2vr::CancelPlayerMeasure(home);
                ForgetLaunch(home);
                throw;
            }
        }, progress);
        progress(installing ? "confirm" : "launch");
        return State(saves, installing);
    } else if (action == "remove") {
        if (!Yes(*request, "confirm")) throw Error("choice");
        files_.Remove(request->Find("previous_build") ? Text(*request, "previous_build") : "");
        launch_watch_ = LaunchWatch::Idle;
    } else if (action == "record") {
        const unsigned mode = !Yes(*request, "on") ? 0 : Yes(*request, "always") ? 2 : 1;
        if (!ds2vr::SetRecordMode(home, mode)) throw Error("write");
    } else if (action == "save") {
        std::string revision;
        auto fit = Profile(&revision);
        if (revision.empty()) throw Error("profile");
        if (revision != Text(*request, "revision")) throw Error("changedfit");
        auto& options = fit.Player();
        fit.SetLanguage(Yes(*request, "pt") ? core::UiLanguage::Portuguese : core::UiLanguage::English);
        options.quality = Number(*request, "quality", 3);
        const auto picture = Number(*request, "picture", 2);
        if (!card_.amd) options.picture = picture;
        options.frames = Number(*request, "frames", 1);
        options.triple72 = Yes(*request, "triple");
        for (const auto key : {"quad80", "ultra", "vr_controller_compatibility"}) {
            const auto* value = request->Find(key);
            if (value && !value->IsBool()) throw Error("choice");
        }
        if (request->Find("quad80")) options.quad80 = Yes(*request, "quad80");
        if (request->Find("ultra")) options.ultra = Yes(*request, "ultra");
        if (const auto* compatibility = request->Find("vr_controller_compatibility"))
            options.vr_controller_compatibility = compatibility->yes;
        if (!options.ReadControls(*request)) throw Error("choice");
        if (const auto* levels = request->Find("graphics"); levels && !options.ReadGraphics(*levels)) throw Error("choice");
        if (request->Find("preferred_hz")) {
            const int hz = Number(*request, "preferred_hz", 120);
            if (!core::PlayerOptions::SupportsRateHint(hz)) throw Error("choice");
            options.preferred_hz = hz;
        }
        for (const auto key : {Key::OwnRenderScale, Key::RenderScale}) {
            const int scale = Number(*request, key == Key::OwnRenderScale ? "own_scale" : "other_scale", 100);
            if (scale < 50 || scale % 5) throw Error("choice");
            if (!card_.amd) fit.Set(key, static_cast<float>(scale));
        }
        for (const auto key : kFields) {
            const auto& range = core::RangeOf(key);
            const auto* value = request->Find(range.key);
            if (!value) continue;
            if (!value->IsNumber() || value->number < range.least || value->number > range.most) throw Error("choice");
            fit.Set(key, static_cast<float>(value->number));
        }
        if (files_.running()) throw Error("running");
        if (revision != Revision(home / "fit.json")) throw Error("changedfit");
        Save(home / "fit.json", fit.Json());
    } else throw Error("choice");
    return State();
} catch (const fs::filesystem_error&) {
    return R"({"ok":false,"error":"path"})";
} catch (const std::exception& failure) {
    return core::Json().Add("ok", false).Add("error", failure.what()).Text();
}

}  // namespace player
