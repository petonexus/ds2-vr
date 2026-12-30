#include "ds2/vr_session.h"

#include <charconv>
#include <format>

#include "core/json.h"
#include "decima/ride_offer.h"
#include "ds2/arms_log.h"
#include "ds2/blow_gate.h"
#include "ds2/board_entry.h"
#include "ds2/board_return.h"
#include "ds2/cargo_label.h"
#include "ds2/cargo_view.h"
#include "ds2/dark_sign.h"
#include "ds2/eye_dlss.h"
#include "ds2/forced_view.h"
#include "ds2/goal_sign.h"
#include "ds2/grenade_probe.h"
#include "ds2/guard_probe.h"
#include "ds2/hidden_frames.h"
#include "ds2/hook_time.h"
#include "ds2/limb_check.h"
#include "ds2/mirror_rest.h"
#include "ds2/notice_watch.h"
#include "ds2/pair_load.h"
#include "ds2/photo_card.h"
#include "ds2/panel.h"
#include "ds2/placement_aim.h"
#include "ds2/player_fit.h"
#include "ds2/qpc.h"
#include "ds2/reflex_rest.h"
#include "ds2/scene_show.h"
#include "ds2/scope.h"
#include "ds2/steering.h"
#include "ds2/texture_room.h"
#include "ds2/ammo_panel.h"
#include "ds2/prompt_icons.h"
#include "ds2/prompt_watch.h"
#include "ds2/vital_watch.h"
#include "ds2/vr_lens.h"
#include "ds2/arm_pace.h"
#include "ds2/board_turbo.h"
#include "ds2/one_eye.h"
#include "ds2/room_view.h"
#include "ds2/rope_report.h"
#include "ds2/walk_gate.h"
#include "ds2/weapon_guard.h"
#include "render/card_steps.h"
#include "render/frame_ring.h"
#include "render/keep_on_card.h"
#include "render/region_ring.h"
#include "xr/body_feed.h"
#include "xr/frame_generation.h"
#include "xr/motion_log.h"

namespace ds2 {

namespace {
const char* ReadingName(FullScene reason) {
    return std::array{"none", "edge", "labels", "ear"}[static_cast<unsigned>(reason)];
}

std::string PulseReport(const DisplayPulses& p) {
    const auto histogram = [](const DisplayPulses::Histogram& bins) {
        std::string out = "[";
        for (const auto& count : bins) {
            if (out.size() != 1) out += ',';
            out += std::to_string(count.load(std::memory_order_relaxed));
        }
        return out + "]";
    };
    return core::Json().Raw("new_every", histogram(p.spacing)).Raw("new_age", histogram(p.age))
        .Raw("reuse_age", histogram(p.repeat_age)).Add("unknown_age", p.unknown.load())
        .Add("returns", p.returns.load()).Add("last_pause_ns", p.last_pause.load())
        .Add("longest_pause_ns", p.longest_pause.load()).Text();
}
}  // namespace

void VrSession::Say(State state, std::string why) {
    const std::lock_guard lock(report_);
    state_ = state;
    why_ = std::move(why);
}

// Only after a successful, fully lit submission. The request can precede it by the duration of a fade.
void VrSession::NoteReadingFrame(FullScene reading) {
    if (reading != FullScene::No) ++reading_frames_;
    if (reading_shown_ == reading) return;
    reading_shown_ = reading;
    if (ports_.log) ports_.log(reading == FullScene::No ? "VR: left the reading screen" :
                               std::string("VR: submitted the reading screen for ") + ReadingName(reading));
}

void VrSession::RecordGun(std::uint64_t tick, unsigned state, const xr::BodyFeed& body, bool flat, bool world) {
    body.EndMotion(state, flat, world);
    // Only this thread changes the history between Start and the join. A steady grip takes no lock.
    if (!gun_controls_.Changed(state)) return;
    const std::lock_guard lock(report_);
    gun_controls_.Push(tick, state);
}

std::string VrSession::Report() const {
    const auto fit = PlayerFit();
    const auto fades = ports_.vehicle_fades ? ports_.vehicle_fades() : "null";
    const auto shots = ports_.shots ? ports_.shots() : core::GunEvents{};
    core::GunEvents controls;
    {
        const std::lock_guard lock(report_);
        controls = gun_controls_;
    }
    const auto pulses = PulseReport(projections_.pulses);
    const auto tick = GetTickCount64();
    const auto spray = spray_.load();
    const auto cases = spray.held ? SprayLoadNow(tick) : SprayLoad{};
    const auto hitches = projections_.hitches.Report(tick);
    const auto board_camera = RecentBoardReturn(tick);
    const auto board_visit = CurrentBoardVisit();
    const auto board_selection = BoardSelectionReport();
    const auto board_entry = BoardEntryReport();
    const auto grenade = GrenadeReport();
    const auto recent_shots = shots.Text(), recent_controls = controls.Text();
    const auto ring = ring_.load();
    const auto subtitles = hud_[0].load();
    const auto load = GamePairLoad().Json(render::GameSteps().capturing() || render::OwnSteps().capturing());
    const auto alone = one_eye::Counted();
    core::Json whys;
    for (const auto& [what, pairs] : alone.whys) if (pairs) whys.Add(what, pairs);
    const std::lock_guard lock(report_);  // the headset's thread waits for it: nothing slow from here on
    const auto fps = fps_rates_.load();
    unsigned pico_limit = 0;
    const auto eye_scale = EyeScale(&pico_limit);
    static constexpr const char* kNames[]{"off", "waiting", "screen", "eyes", "stopping", "failed"};
    static constexpr const char* kHolds[]{"unknown", "nothing", "text"};
    static constexpr const char* kRide[]{"none", "unavailable", "disabled", "board", "truck", "motorcycle",
                                         "terminal_hold", "terminal_tap", "construction_hold", "construction_tap", "ladder_tap"};
    static_assert(std::size(kRide) == static_cast<unsigned>(decima::RideAction::LadderTap) + 1);
    const auto ride_reason = ride_disabled_reason_.load();
    const auto parts = LastForcedView(GetTickCount64());
    const auto rope = LastRope(GetTickCount64());
    const auto misses = [&](core::HeadMiss why) { return misses_[static_cast<std::size_t>(why)].load(); };
    return core::Json().Add("ok", state_ != State::Failed).Add("why", why_).Add("on", on_.load())
        .Add("state", kNames[static_cast<int>(state_.load())]).Add("pair", pair_).Add("screen_reason", screen_).Add("pair_ended", pair_end_.last()).Add("first_person", first_person_)
        .Add("board_fast_returns", board_fast_returns_.load()).Add("board_exit_camera_tick", board_camera.exit)
        .Add("board_return_camera_tick", board_camera.returned)
        .Add("board_visit", board_visit)
        .Raw("board_return", board_selection)
        .Raw("board_entry", board_entry)
        .Add("board_submission_exit_tick", board_presentation_.exit)
        .Add("board_return_screen_tick", board_presentation_.screen).Add("board_return_stereo_tick", board_presentation_.stereo)
        .Add("board_return_stereo_light", board_presentation_.light)
        .Add("blow_blocked", BlowsBlocked()).Add("blow_escape", BlowsToFree())
        .Add("sample_tick_ms", tick).Raw("gun_controls", recent_controls).Raw("player_shots", recent_shots)
        .Raw("vehicle_fade", fades).Raw("grenade", grenade)
        .Add("tracked_controllers", tracked_controllers_.load()).Add("display_period_ns", display_period_ns_.load()).Raw("display_pulses", pulses)
        .Add("stereo_unique", projections_.unique.load()).Add("stereo_reused", projections_.reused.load())
        .Add("flat_or_fading", projections_.flat.load()).Add("invalid_projection", projections_.invalid.load())
        .Add("pair_intervals", projections_.intervals.load()).Add("interval_errors", projections_.errors.load())
        .Add("present_gaps", projections_.present_gaps.load()).Add("projection_gaps", projections_.projection_gaps.load())
        .Raw("hitches", hitches).Raw("late_ends", late_ends_.Json()).Raw("hooks", HookTimes()).Raw("pair_load", load).Raw("arms_log", GameArmsLog().Json())
        .Raw("game_memory", memory_.Json(tick)).Raw("texture_store", TextureRoomJson())
        .Add("eye_percent", eye_scale * 100).Add("pico_limit_percent", pico_limit).Raw("eye_share", shares_.Json())
        .Add("scene_failed", scene_failed_.load()).Add("scene_flat", scene_flat_.load())
        .Add("scene_read", ReadingName(SceneReading())).Add("scene_read_shown", ReadingName(reading_shown_))
        .Add("scene_read_frames", reading_frames_.load())
        .Add("xr_failures", xr_failures_.load()).Add("xr_empty", xr_empty_.load())
        .Add("pair_path_qpc_hz", QpcFrequency()).Raw("pair_path", pair_path_.Report())
        .Add("pairs", pairs_.load()).Add("pairs_per_second", rate_.load()).Add("frames", frames_.load())
        .Add("fps_overlay_frames", fps_frames_.load()).Raw("fps_original", fps.ready ? std::to_string(fps.originals) : "null")
        .Raw("fps_generated", fps.ready && !fps.external ? std::to_string(fps.generated) : "null")
        .Raw("fps_submitted", fps.ready ? std::to_string(fps.submitted) : "null")
        .Raw("fps_pair_peak_ms", fps.ready && fps.peak_ms ? std::to_string(fps.peak_ms) : "null")
        .Add("frames_repeated", repeated_.load()).Add("frame_generation", frame_generation_.load())
        .Add("own_frames", own_frames_.load()).Add("own_frames_off", own_off_).Add("own_made", own_counts_.made.load()).Add("own_plain", own_counts_.plain.load())
        .Add("own_beyond", own_counts_.beyond.load()).Add("own_stood", own_counts_.stood.load()).Add("own_no_head", own_counts_.no_head.load()).Add("own_no_motion", own_counts_.no_motion.load())
        .Add("own_gaps", own_counts_.gaps.load()).Add("own_card_us", own_counts_.card_us.load()).Add("own_list_us", own_counts_.list_us.load())
        .Raw("own_steps_us", render::OwnSteps().Json()).Raw("game_steps_us", render::GameSteps().Json())
        .Add("picture_form", PictureFormKey(CurrentPictureForm())).Raw("picture_whole", WholeEyesReport()).Add("card_busy_percent", shares_.busy() * 100)
        .Add("views_sent", alone.views).Add("two_view_pairs", alone.other + alone.both)
        .Add("one_eye", alone.views == 1).Add("one_eye_single", alone.single).Add("one_eye_both", alone.both).Raw("one_eye_whys", whys.Text())
        .Add("one_eye_why", alone.why).Add("one_eye_arms_cm", 100 * alone.arms).Add("one_eye_yields", alone.yields).Add("one_eye_reliefs", alone.reliefs).Raw("one_eye_limbs", LimbsReport()).Add("one_eye_made", eye_builds_.made()).Add("one_eye_skipped", eye_builds_.skipped())
        .Add("one_eye_card_us", eye_builds_.card_us()).Add("one_eye_larger_anew", LargerAnew()).Add("one_eye_wide", LoneEyeWidth())
        .Add("own_lead_ms", own_counts_.lead_ms.load())
        .Add("own_pace", ReflexState()).Add("own_middle", GamePairGuides().middle()).Add("own_middles", own_counts_.middles.load())
        .Add("own_guides", GamePairGuides().kept()).Add("own_guides_refused", GamePairGuides().refused())
        .Add("own_ranked", render::Ranks().given.load()).Add("own_rank_refused", render::Ranks().refused.load())
        .Add("sharpness_percent", fit.Get(core::FitKey::Sharpness))
        .Add("render_scale_percent", fit.Get(RenderScaleKey()))
        .Add("pair_limit_hz", GamePairClock().Limit()).Add("pair_phase_us", GamePairClock().phase_us())
        .Add("pair_waits", GamePairClock().waits())
        .Add("pair_wait_us", GamePairClock().waited_us()).Add("gpu_retries", gpu_retries_.load())
        .Add("pairs_after_wait", pairs_after_wait_.load()).Add("measured_pairs", measured_pairs_.load())
        .Add("present_to_copy_us", present_to_copy_us_.load())
        .Add("ofxr_clock", ofxr_clock_.load()).Add("ofxr_waits", ofxr_waits_.load())
        .Add("ofxr_pair_wakes", ofxr_pair_wakes_.load()).Add("ofxr_head_checks", ofxr_head_checks_.load())
        .Add("ofxr_heads", ofxr_heads_.load()).Raw("ofxr_guides", xr::GuideReport()).Raw("turn_image", turn_image_.Text()).Raw("turn_steps", shown_turn_.Text()).Raw("recording", record_.Json())
        .Add("heads_named", named_.load()).Add("heads_guessed", guessed_.load())
        .Add("heads_no_camera", misses(core::HeadMiss::NoCamera)).Add("heads_expired", misses(core::HeadMiss::Expired))
        .Add("heads_no_serial", misses(core::HeadMiss::NoSerial)).Add("heads_stale", misses(core::HeadMiss::Stale))
        .Add("heads_not_found", misses(core::HeadMiss::NotFound)).Add("screens_reused", screens_reused_.load())
        .Add("pictures", ring ? ring->pushed() : 0).Add("skipped", ring ? ring->skipped() : 0)
        .Raw("hidden_frames", HiddenFramesReport())
        .Add("eye_width", eye_width_).Add("eye_height", eye_height_).Add("headset_width", headset_width_)
        .Add("headset_height", headset_height_).Raw("eye_field", FieldText(lens_))
        .Add("separation_mm", lens_ ? lens_->separation * 1000 : 0.f).Add("eyes_after_ms", eyes_after_.load())
        .Add("subtitles", kHolds[subtitles_hold_.load()]).Add("subtitles_light", subtitles_light_.load())
        .Add("subtitle_frames", subtitle_frames_.load()).Add("prompt", kHolds[prompt_hold_.load()])
        .Add("prompt_width", prompt_box_.load() >> 16).Add("prompt_height", prompt_box_.load() & 0xFFFF)
        .Add("prompt_light", prompt_light_.load()).Add("prompt_frames", prompt_frames_.load()).Add("ear_frames", ear_frames_.load())
        .Add("native_notices", parts.notices).Add("notice_frames", notice_frames_.load()).Add("word_frames", word_frames_.load()).Add("way_frames", way_frames_.load()).Add("dark_frames", DarkFrames())
        .Add("marks_apart_mdeg", marks_apart_.load())
        .Add("ride_offer", kRide[ride_action_.load()]).Add("ride_hint_frames", ride_frames_.load())
        .Raw("ride_disabled_reason", ride_reason ? std::to_string(*ride_reason) : "null")
        .Add("site_hint_frames", site_frames_.load()).Raw("input_offers", offers_.Json()).Raw("prompts", PromptsJson())
        .Add("native_parts", parts.read).Add("native_forced", parts.forced).Add("native_prompts", parts.prompts)
        .Add("native_icons", parts.icons).Add("native_marks", parts.marks).Raw("room", RoomReport(parts.room, room_frames_.load())).Raw("mirror", MirrorReport())
        .Add("breath_open", g_breath_open.load()).Add("breaths", g_breaths.load()).Add("running", g_running.load()).Add("run_boosts", g_run_boosts.load())
        .Add("board_turbo", BoardTurbo(GetTickCount64()).value_or(core::BoostWord{}).on).Add("board_turbos", g_turbos.load())
        .Add("arm_pace", g_arm_pace.load()).Add("breath_pace", g_breath_pace.load())
        .Add("breath_sticks", g_breath_sticks.load())
        .Raw("breath_mmps", std::format("[{},{},{}]", g_breath_speed.own.load(), g_breath_speed.asked.load(), g_breath_speed.moved.load()))
        .Add("preview_guides", g_preview_guides.load())
        .Add("scope_frames", g_scope_frames.load()).Add("photo_count_frames", g_count_frames.load()).Add("photo_card_frames", g_card_frames.load())
        .Add("cargo_label_frames", g_cargo_label_frames.load()).Add("cargo_list_frames", g_cargo_list_frames.load())
        .Add("cargo_list_row", g_cargo_list_row.load()).Add("cargo_list_note", kCargoNotes[static_cast<std::size_t>(g_cargo_list_note.load())])
        .Add("rope_mode", rope.mode).Add("rope_slope", rope.slope).Add("rope_wall", rope.wall).Add("rope_climbs", rope.climbs)
        .Add("wrist_seen", wrist_seen_.load()).Add("wrist_light", wrist_light_.load()).Raw("wrist_monitor", wrist_trace_.Json())
        .Add("spare_held", spare_held_.load()).Add("spare_ready", spare_ready_.load()).Add("reload_refusal", reload_refusal_.load())
        .Raw("truck_lever", truck_lever_.load().Text()).Raw("handlebar", handlebar_.load().Text()).Add("motion_log", xr::MotionLog::status.load())
        .Add("spare_pairs", spare_pairs_.load()).Add("empty_pairs", empty_pairs_.load())
        .Raw("balance", balance_.Json()).Add("water_cues", water_cues_.load()).Add("vital_frames", vital_frames_.load()).Raw("last_vitals", LevelsJson(last_vitals_.load()))
        .Raw("guard_hits", GuardHitsJson()).Raw("weapon_guard", WeaponGuardJson()).Raw("notices", NoticesJson())
        .Raw("prompt_icons", PromptIconsJson(GetTickCount64()))
        .Raw("wrist_battery", WristBattery().Json(GetTickCount64())).Raw("suit_battery", SuitBatteryJson(GetTickCount64()))
        .Add("spray_held", spray.held).Raw("spray_at", spray.at < 0 ? "null" : std::to_string(spray.at))
        .Add("spray_self", spray.self).Add("spray_grip", spray.grip).Add("spray_points", spray.points)
        .Add("spray_pulls", spray.pulls).Add("spray_fire", spray.fire).Add("spray_change", spray.change)
        .Add("spray_pieces", cases.pieces).Add("spray_read", cases.read).Add("spray_cased", cases.cased)
        .Raw("spray_worst", cases.worst && cases.worst->percent ? std::to_string(*cases.worst->percent) : "null")
        .Raw("spray_load", SprayLoadJson(cases))
        .Raw("wrist_ammo", AmmoPanelJson(GetTickCount64())).Raw("wrist_case", WristCaseJson(GetTickCount64()))
        .Add("wrist_tile", core::WristReader::TileOf(wrist_request_.load()))
        .Add("wrist_goal_state", GoalStatus(wrist_goal_.load())).Add("wrist_goal_frames", wrist_goal_frames_.load())
        .Raw("wrist_step", LastStep().Json(GetTickCount64())).Raw("goal_arrow", GoalArrowJson(GetTickCount64()))
        .Add("wrist_frames", wrist_frames_.load()).Add("wrist_upper_frames", wrist_upper_frames_.load()).Add("panel", panel_open_.load())
        .Add("subtitle_reads", subtitles ? subtitles->reads() : 0).Add("subtitle_skipped", subtitles ? subtitles->skipped() : 0)
        .Add("hud_copies", subtitles ? subtitles->pushed() : 0).Text();
}

std::string VrSession::PanelCommand(std::string_view request) {
    auto read = Panel::ReadList(request);  // the disk, before any lock
    const std::lock_guard lock(panel_lock_);
    if (panel_) return panel_->Command(request, std::move(read));
    return core::Json().Add("ok", false).Add("why", on_ ? "the headset session is not up yet" : "VR is off").Text();
}

std::string VrSession::ShareCommand(std::string_view request) {
    int percent = 0;
    const auto read = std::from_chars(request.data(), request.data() + request.size(), percent);
    const bool held = read.ec == std::errc{} && read.ptr == request.data() + request.size() && percent >= 50 && percent <= 100;
    const bool finds = own_frames_ && running();
    if (finds && held) HoldEyeScale(static_cast<float>(percent) / 100);
    if (finds && request == "auto") HoldEyeScale({});
    return core::Json().Add("ok", request.empty() || (finds && (held || request == "auto"))).Add("eye_percent", EyeScale() * 100).Add("chosen", EyeScaleHeld())
        .Raw("eye_share", shares_.Json()).Text();
}

}  // namespace ds2
