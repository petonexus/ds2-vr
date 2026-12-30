#include "ds2/vr_session.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <future>
#include <vector>

#include "core/eye_size.h"
#include "core/gun_hand.h"
#include "core/head_anchor.h"
#include "core/ideas.h"
#include "core/json.h"
#include "core/pair_pace.h"
#include "core/prompt.h"
#include "core/screen.h"
#include "ds2/ammo_panel.h"
#include "ds2/fps_overlay.h"
#include "ds2/photo_card.h"
#include "ds2/arm_pace.h"
#include "ds2/board_turbo.h"
#include "ds2/arm_probe.h"
#include "ds2/cargo_view.h"
#include "ds2/eye_fsr.h"
#include "ds2/far_mark.h"
#include "ds2/forced_view.h"
#include "ds2/goal_sign.h"
#include "ds2/gun_aim.h"
#include "ds2/hand_cargo.h"
#include "ds2/head_pulse.h"
#include "ds2/hook_time.h"
#include "ds2/like_sign.h"
#include "ds2/news_view.h"
#include "ds2/one_eye.h"
#include "ds2/pair_load.h"
#include "ds2/panel.h"
#include "ds2/part_overlay.h"
#include "ds2/placement_aim.h"
#include "ds2/player_fit.h"
#include "ds2/prompt_icons.h"
#include "ds2/prompt_watch.h"
#include "ds2/qpc.h"
#include "ds2/reflex_rest.h"
#include "ds2/render_size.h"
#include "ds2/board_entry.h"
#include "ds2/ride_hint.h"
#include "ds2/ride_pickup.h"
#include "ds2/room_ring.h"
#include "ds2/scene_head.h"
#include "ds2/wrist_cargo.h"
#include "ds2/short_wait.h"
#include "ds2/steering.h"
#include "ds2/smooth_projection.h"
#include "ds2/scope.h"
#include "ds2/turn_margin.h"
#include "ds2/vital_watch.h"
#include "ds2/vr_backdrop.h"
#include "ds2/vr_lens.h"
#include "ds2/vr_photo.h"
#include "ds2/walk_gate.h"
#include "render/frame_ring.h"
#include "render/frame_views.h"
#include "render/card_steps.h"
#include "render/gpu_work.h"
#include "render/panel_picture.h"
#include "render/ray_strip.h"
#include "render/region_blit.h"
#include "render/region_views.h"
#include "render/sbs_blit.h"
#include "xr/convert.h"
#include "xr/body_feed.h"
#include "xr/frame_generation.h"
#include "xr/gap_head.h"
#include "xr/gear_wheel.h"
#include "xr/menu_button.h"
#include "xr/motion_log.h"
#include "xr/session.h"
#include "xr/vibrator.h"
#include "xr/watch_pages.h"

namespace ds2 {
namespace {

bool Has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

std::shared_ptr<const render::RingPicture> ReadNewest(render::FrameRing& ring, FlowRead* trace) {
    if (!trace) return ring.Newest();
    trace->before = QpcTicks();
    auto picture = ring.Newest();
    trace->after = QpcTicks();
    if (picture) trace->newest = {picture->id, picture->publication};
    return picture;
}

XrPosef ToXr(const core::Pose& pose) {
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w},
            {pose.position.x, pose.position.y, pose.position.z}};
}

}  // namespace

struct VrSession::Output {
    std::unique_ptr<OwnFrames> own;  // first, so it goes last: the session and the lists use its queue
    bool own_blamed = false;         // an error from here on may come from the mod's own frames
    bool own_idle = false;           // they do not come, and the game is not held back for them
    std::unique_ptr<xr::Runtime> runtime;
    std::unique_ptr<xr::Session> session;
    std::unique_ptr<xr::TouchInput> touch;  // goes before the session
    std::unique_ptr<xr::BodyFeed> body;
    xr::Vibrator vibrator;
    TurnMargin margin;
    Scope scope;
    SteadyHeading steady;
    RestHead rest_head;
    ShortWait wait;
    std::unique_ptr<render::SbsBlit> blit;
    std::unique_ptr<render::DenseEyes> dense;  // while the headset's images hold more pixels than the picture
    VrBackdrop backdrop;
    VrPhoto photo;  // the card may still copy into it until its lists are gone
    std::unique_ptr<render::GpuWork> gpu;

    render::FrameViews views;
    std::shared_ptr<const render::RingPicture> picture;
    const render::SbsSource* source = nullptr;
    xr::QuadPlane plane{{{0, 0, 0, 1}, {0, 0, -core::kScreenAway}}, 1, 1};
    xr::QuadPlane quad = plane;  // what is actually submitted, including a temporary reading screen
    core::StandingScreen read_screen;
    FullScene reading = FullScene::No;
    core::Fade fade;
    core::Fade::Shown shown{true, 0, false};
    bool board_return_pending = false, may_enter = false, entry_pressed = false;
    core::BoardPresentation board;
    core::StandingScreen screen;  // the plane stands where it opened
    xr::DrawnEyes drawn{};
    core::Magazines magazines;
    float drawn_separation = 0;
    PairIntervals projected;
    bool tracked_source = false;
    xr::LastImage last_image;  // a released image can follow a new pose without resampling it
    xr::ControllerFrame controllers;
    struct Sent {
        std::uint64_t tick, serial;
        std::array<XrPosef, 2> poses;
        std::array<XrFovf, 2> fov;
        bool tracked;
        XrTime display;
        std::uint64_t epoch;
        core::Magazines magazines;
        float separation;
        std::uint64_t lease;
        std::optional<float> smooth_heading;
        bool scoped;
        std::optional<std::array<XrFovf, 2>> window; core::Grips grips; core::Quat look; std::array<bool, 2> carries;  // as OwnFrames::Head has them
    };
    XrTime source_display = 0;
    std::uint64_t source_epoch = 0, source_lease = 0;
    std::optional<float> source_heading;
    core::PairPhase cadence;
    std::deque<Sent> sent;  // the heads the game took lately
    xr::GapHead gap;
    void Remember(const xr::StereoFrame& frame, const EyeLens& lens, bool smooth) {
        sent.push_back({frame.view_tick, frame.view_serial, frame.DrawnFrom(), Angles(Scope::Shown(lens)), xr::Tracked(frame, true),
                        frame.display_time, frame.view_epoch, body->drawn_magazines(), lens.separation,
                        exploring ? ParseHeadId(body->head_lease()).value_or(0) : SceneHead::kLease, smooth ? std::optional(body->turned()) : std::nullopt, lens.from.has_value(), dense && lens.own ? std::optional(Angles(*lens.own)) : std::nullopt, xr::GripsOf(controllers), xr::ToCore(frame.views[0].pose).orientation, body->carries()});
        if (sent.size() > 64) sent.pop_front();
    }
    float light() const { return shown.light * scope.light() * (picture ? picture->head.light : 1); }  // of the picture, with every fade
    std::uint64_t permit_at = 0, lead_at = 0, count_at = 0, counted = 0;
    bool observing = false, exploring = false, exiting = false;
    RoomReturn room_return;
    std::string pages;  // the open pages of the game's menu
    std::future<void> release;  // of the game's camera, which waits for a frame of the game's: never in the way of the headset's

    std::unique_ptr<render::RegionBlit> hud_blit;  // subtitles, wrist, notices and prompts
    std::future<std::unique_ptr<render::RegionBlit>> hud_blit_made;  // Compile HUD shaders while both eyes start.
    render::RegionViews hud_views;
    std::array<render::RegionNewest, 4> hud_pictures;  // hold each crop with its own picture while the next copy runs
    std::array<xr::Overlay, xr::MaximumOverlays> overlays{};  // the subtitles, the wrist's loupe or the notices in the corner, its monitor, the prompts, the rounds, the panel, the ray to the wheel, the last photo
    static constexpr std::size_t kPanelPlace = 5, kRayPlace = 6, kCardPlace = 7;
    core::SubtitlePlace subtitle_place;
    core::PromptView prompt_place; ScenePrompts scene_prompts;
    core::WristScreen screen_place;
    core::Appear subtitles_appear;
    core::WristFacing wrist_facing, always_facing, touch_facing;
    core::WristRoll monitor_roll;
    std::optional<core::Pose> monitor_pose, always_pose, touch_pose;  // the last: where a finger presses View beside the flat screen
    bool wrist_look = false;
    core::OrderPages order_pages;
    std::vector<core::WristOrder> wrist_orders;  // the pages' orders, without the main mission's
    std::optional<core::WristOrder> main_order;  // the current step of the main mission, shown large
    GoalSign goal_sign;                          // and the way to it
    RideCompass compass;
    const void* order_player = nullptr;
    std::uint64_t order_at = 0;
    core::WristReader reader;
    xr::WatchPages pages_input;
    xr::GearWheel gear;
    CargoView cargo_view; PromptWatch prompts; NewsView news;
    std::optional<core::Pose> wrist_screen;
    std::unique_ptr<render::PanelUi> monitor;
    std::unique_ptr<render::PanelPicture> monitor_picture;
    AmmoPanel ammo;
    FpsOverlay fps;
    PhotoCard photo_card;
    bool PrepareWrist(bool world, bool tracked, const core::Pose& head, std::uint64_t now);
    void ClearWrist(std::uint64_t now, bool keep_monitor = false);
    void RefreshOrders(const void* player, std::uint64_t now);
    void ReadWristPages(bool watch, const core::Pose& head, std::uint64_t tick, WristTrace& trace);
    void PlaceMonitor(const void* player, std::uint64_t now, WristTrace& trace);
    WristBlock wrist_block = WristBlock::Context;
    std::uint64_t wrist_epoch = 0, wrist_now = 0;
    core::WristCargo cargo;
    const void* cargo_player = nullptr;
    std::uint64_t cargo_at = 0;
    bool for_player = false;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<render::RayStrip> ray_strip;
    std::unique_ptr<render::PanelPicture> panel_picture;  // after the panel, so it goes first: it draws in the panel's context

    const std::optional<decima::RideTables> rides = decima::ResolveRideTables();
    RideHint ride; ApartHint apart; RingHint room_ring; std::uint64_t apart_refused_at = 0;
    ZiplineHint line_hint; RopeHint rope_hint;
    std::optional<decima::ZiplineChoice> entry_line;
    core::PromptView entry_place; std::optional<core::PanelPlane> entry;
    std::optional<std::pair<PreviewLabel, core::PanelPlane>> project_label; std::optional<core::EdgeStrip> edge_light;
    std::optional<core::Quat> ladder_dot;
    core::LeanPull lean_light;  // the side to show, if the player wants to see it
    render::Interaction entry_kind{};
    std::array<core::Tick, 2> idle_ticks{};
    void Idle(bool may, const core::Pose& head, const xr::StereoFrame& frame, const VrPorts& ports);
    xr::PerHand<core::Tick> TakeTicks();
    void Do(core::WheelAction action, const VrPorts& ports); void DoWheel(const VrPorts& ports);
    void NoteEntryPress(bool down); void OfferApart(bool world, std::uint64_t now);
    void PlaceEntry(bool eligible, bool line_visible, bool offered, bool speech, const core::EyePair& eyes,
                    const core::Fit& fit, std::uint64_t now);
    LikeSign like_sign; core::TipCard tip; void OfferTip(bool may, const core::EyePair& eyes, const core::Fit& fit, std::uint64_t now, const VrPorts& ports);
    SightView presented{}; bool sight_ready = false;
    VitalWatch vitals; std::uint64_t condition_at = 0;
    GoalWatch goal; bool goal_ready = false, details_ready = false;
    core::Vitals levels; bool monitor_ready = false;
    void ShowPanel(bool open, bool aiming, const xr::StereoFrame& frame, std::atomic<std::uint64_t>& notices, WristTrace& trace);

    bool DrawHud(std::size_t part, ID3D12Resource* image, const xr::OverlayPixels& pixels);
    void ShowPart(std::size_t part, const render::RegionNewest& newest, float light, const core::Pose& pose, float width,
                  const core::PixelRect& box = {}, int place = -1);  // `place`: another overlay than the one with its number

    // Never trade a known pose for an estimate, or cross a change of tracking space or camera.
    bool CanRefresh(const render::RingPicture& next) const {
        if (!tracked_source || next.publication <= picture->publication || next.head.board.exit != picture->head.board.exit ||
            next.head.pose_lease != source_lease || next.head.serial < picture->head.serial) return false;
        const auto head = std::ranges::find(sent, next.head.serial, &Sent::serial);
        return head != sent.end() && head->tracked && head->epoch == source_epoch && next.head.Names(head->serial, head->lease);
    }

    void PlaceScreen(const xr::StereoFrame& frame, const EyeLens& lens);

    // A picture that does not name its head (a game without the mod's renderer, or a head that was fading) gets the newest
    // head the game had taken 11 ms before it presented it: 9 to 13 ms, measured on the game's own camera.
    static constexpr std::uint64_t kPictureAgeMs = 11;

    std::optional<OwnFrames::Head> HeadOf(const render::RingPicture& next) const;
    void OwnSubmitted(const VrPorts& ports, XrTime display, XrDuration refresh);
    bool BoardViewReady(const render::RingPicture& next, BoardCameraReturn returning, std::uint64_t now) const;

    // `named`: the picture named the head it was drawn with, and that head was found among those sent.
    bool Take(std::shared_ptr<const render::RingPicture> next, std::string& error, bool& named) {
        const auto* view = views.Of(next, *blit, *gpu, error);
        if (!view) return false;
        source = view;
        picture = std::move(next);
        const float aspect = static_cast<float>(picture->width) / static_cast<float>(picture->height);
        plane.width = core::ScreenWidth(aspect);
        plane.height = plane.width / aspect;
        named = tracked_source = false;
        source_display = 0;
        source_epoch = source_lease = 0;
        source_heading.reset();
        magazines = {};
        if (picture->head.serial) {
            const auto head = std::ranges::find(sent, picture->head.serial, &Sent::serial);
            // Keep the conflicting lease for the pair trace while falling back to an estimated pose.
            if (head != sent.end()) source_lease = head->lease;
            if (head != sent.end() && picture->head.Names(head->serial, head->lease)) {
                drawn = {head->fov, head->poses}, drawn.window = head->window;
                scope.Took(head->scoped, picture->flat, GetTickCount64());
                source_display = head->tracked ? head->display : 0;
                source_epoch = head->epoch;
                source_heading = head->smooth_heading;
                tracked_source = head->tracked;
                magazines = head->magazines;
                drawn_separation = head->separation;
                named = true;
                return true;
            }
        }
        LARGE_INTEGER now{}, rate{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&rate);
        const auto age = static_cast<std::uint64_t>(std::max<std::int64_t>(now.QuadPart - picture->qpc, 0) * 1000 / rate.QuadPart);
        const auto tick = GetTickCount64();
        const auto drawn_at = tick - std::min(tick, age + kPictureAgeMs);
        bool scoped = scope.shown();
        for (const auto& head : sent) {
            if (head.tick > drawn_at && drawn.poses) break;
            drawn = {head.fov, head.poses}, drawn.window = head.window;
            scoped = head.scoped;
        }
        // Where the head was is a guess, but with one eye at a time the picture says through which lens it was drawn.
        if (const auto* lens = DrawnThrough(sent, picture->head.lens); lens && drawn.poses) drawn.fov = lens->fov, drawn.window = lens->window, scoped = lens->scoped;
        scope.Took(scoped, picture->flat, tick);
        return true;
    }
    void TraceTake(PairPath& path, FlowTake* trace) const {
        const auto& head = picture->head;
        const auto at = QpcTicks();
        if (trace) *trace = {{picture->id, picture->publication}, at};
        path.Take({picture->id, picture->publication, head.draw_id, picture->qpc, at,
                   head.serial, head.pose_lease, source_lease, source_lease ? source_epoch : 0, source_display,
                   head.draw_qpc, picture->flat});
    }
};

#include "ds2/vr_overlay.inl"

void VrSession::Start(bool soon) {
    if (on_ && !done_) return;
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    Close();
    if (!ReleasePictures()) {
        on_ = false;
        Say(State::Failed, "the previous picture is still in use");
        return;
    }
    stop_ = done_ = false;
    soon_ = soon;
    pairs_ = frames_ = rate_ = eyes_after_ = named_ = guessed_ = repeated_ = gpu_retries_ = 0;
    screens_reused_ = board_fast_returns_ = 0;
    fps_rates_ = core::FpsReading{}, fps_frames_ = 0;
    reading_shown_ = FullScene::No, reading_frames_ = 0;
    projections_.Reset(), late_ends_.Reset(), offers_.Reset();
    pair_path_.Reset(QpcTicks());
    xr_failures_ = xr_empty_ = 0, display_period_ns_ = 0;
    pairs_after_wait_ = measured_pairs_ = present_to_copy_us_ = 0;
    turn_image_.Reset(), shown_turn_.Reset();
    back_ = {}, interrupted_at_ = 0, away_ = {};
    ofxr_clock_ = frame_generation_ = false;
    own_frames_ = OwnFrames::Asked(), own_trial_ = {};
    ofxr_waits_ = ofxr_pair_wakes_ = ofxr_head_checks_ = ofxr_heads_ = 0;
    for (auto& miss : misses_) miss = 0;
    subtitle_frames_ = wrist_frames_ = prompt_frames_ = ear_frames_ = room_frames_ = way_frames_ = notice_frames_ = word_frames_ = wrist_upper_frames_ = wrist_goal_frames_ = 0;
    wrist_trace_.Reset();
    wrist_goal_ = decima::GoalState::Off;
    ride_action_ = 0;
    ride_disabled_reason_.store(std::nullopt);
    ride_frames_ = site_frames_ = vital_frames_ = 0;
    last_vitals_ = core::Vitals{};
    subtitles_hold_ = prompt_hold_ = 0;
    subtitles_light_ = wrist_light_ = prompt_light_ = 0;
    spray_ = core::SprayState{};
    wrist_seen_ = false;
    wrist_request_ = 0;
    frame_generation_known_ = false;
    started_ = GetTickCount64();
    {
        const std::lock_guard lock(report_);
        gun_controls_ = {};
        board_presentation_ = {};
        own_off_.clear();
        screen_.clear();
    }
    on_ = true;
    Say(State::Waiting);
    thread_ = std::jthread([this] {
        // After a fault only the destructor may touch what this thread left behind.
        if (!ports_.guard([](void* self) { static_cast<VrSession*>(self)->Run(); }, this)) {
            GiveBackRenderSize();  // the game goes back to the desktop's size even after a fault, and to its own Reflex
            ports_.guard([](void*) { GiveBackReflex(); }, nullptr);
            Say(State::Failed, "the session faulted");
        }
        done_ = true;
    });
}

#include "ds2/vr_open.inl"

#include "ds2/vr_lead.inl"
#include "ds2/vr_actions.inl"
#include "ds2/vr_scope.inl"

bool VrSession::Frame(std::string& error) {
    auto& out = *output_;
    if (const auto* why = fsr::PlayerFailure(); why || !out.session->Poll(error)) {
        if (why) error = why;
        else if (error.empty()) error = "the headset ended the session";
        out.own_blamed = false;
        return false;
    }
    if (!out.session->running()) {
        RestReflex(false);  // the headset is off the head: the game goes on without pairs
        Sleep(5);
        return true;
    }
    FlowFrameScope flow(pair_flow_);
    const auto proof = eye_proof_.ticket();
    if (auto next = out.own ? out.own->Newest(*ring_.load(), [&](const auto& picture) { return out.HeadOf(picture); }) :
                              ReadNewest(*ring_.load(), flow ? &flow->early : nullptr); next) {
        if (core::PictureChanged(opened_for_, {next->width, next->height})) {
            pair_flow_.Invalidate();
            if (proof) eye_proof_.Invalidate();
            pair_path_.Reopen(QpcTicks());
            resized_ = true;
            return false;
        }
        const auto now = GetTickCount64();
        const bool confirmed_return = out.shown.flat && !next->flat && next->head.board.exit &&
                                      out.exploring && !panel_open_ && ports_.exploring() &&
                                      out.BoardViewReady(*next, RecentBoardReturn(now), now) && out.gpu->available();
        out.shown = InCabTurn(out.fade.Follow(next->flat, now, confirmed_return));
        if (out.shown.changed) out.board_return_pending = confirmed_return && out.shown.light >= 0.5f;
        // While one kind of picture fades out, the last one of that kind stays.
        bool named = false;
        if (next->flat == out.shown.flat && (!out.picture || next->id != out.picture->id)) {
            if (!out.Take(std::move(next), error, named)) return false;
            out.TraceTake(pair_path_, flow ? &flow->early_take : nullptr);
            if (!out.picture->flat) {
                ++(named ? named_ : guessed_);
                if (!named) ++misses_[static_cast<std::size_t>(out.picture->head.miss)];
            }
        }
    }

    // Menus and scenes that the game draws once stand in the room as a screen.
    const bool flat = !out.picture || out.picture->flat || !out.drawn.poses;
    const bool generation = frame_generation_.load();
    out.session->LookAhead(generation || out.own, out.own ? out.own->lead() : 0);
    if (generation) RestReflex(ReflexRests(false, out.picture != nullptr, flat));  // the mod's own frames say it after each one
    const bool again = out.picture && out.session->can_repeat() && out.last_image.Same(out.picture->id, out.light(), flat) && !(out.own && out.own->Between(*out.picture));
    // With the frame-generation layer active a repeated frame is not submitted at all: it would count as a real one.
    if (!xr::SubmitFrame(again, flat, generation)) {
        if (flow) flow->result = FlowEnd::Suppressed;
        RefreshHead();
        ++ofxr_waits_;
        const auto wake = pair_wake_.Wait(8);  // still poll focus, stop and permission on a stalled producer
        if (wake == WAIT_OBJECT_0) ++ofxr_pair_wakes_;
        if (wake == WAIT_FAILED) out.wait.Millisecond();
        return true;
    }
    // Only this thread submits work. Check before acquiring an XR image: giving it back undrawn would
    // end a frame without the world. Repeating an already released pair needs no allocator.
    if (!again && !out.gpu->available(&error)) {
        if (flow) flow->result = FlowEnd::Allocator;
        if (!error.empty()) return false;
        ++gpu_retries_;
        if (!flat) RefreshHead();
        out.wait.Millisecond();
        return true;
    }
    bool drew = false, located = false, wrist_observed = false;
    XrTime projected_at = 0, sampled_at = 0;
    std::uint64_t projected_epoch = 0;
    bool reused_image = false, made = false;
    render::SbsCopy eye_copy{};
    std::string lost;
    // OFXR paces the app inside xrWaitFrame. A scheduled pair can be old by the time it returns.
    // Outside OFXR only a repeat can be replaced.
    bool replaced = false;
    std::function<bool()> try_newer;
    if (!out.own && (again || generation)) try_newer = [&] {
        const auto decline = [&](FlowLate why) {
            if (flow) flow->reason = why;
            return false;
        };
        if (out.shown.light != 1 || stop_ || !out.picture) return decline(FlowLate::Guard);
        auto next = ReadNewest(*ring_.load(), flow ? &flow->late : nullptr);
        if (!next) return decline(FlowLate::Empty);
        if (next->flat) return decline(FlowLate::LayerOrSize);
        if (next->id == out.picture->id) return decline(FlowLate::Same);
        if (core::PictureChanged(opened_for_, {next->width, next->height})) return decline(FlowLate::LayerOrSize);
        if (generation && (out.board_return_pending || !out.CanRefresh(*next))) return decline(FlowLate::Guard);
        if (!out.gpu->available(&lost)) return decline(FlowLate::Allocator);
        bool named = false;
        if (!out.Take(std::move(next), lost, named)) return decline(FlowLate::Bind);
        out.TraceTake(pair_path_, flow ? &flow->late_take : nullptr);
        if (flow) flow->reason = FlowLate::Taken;
        if (!generation) ++(named ? named_ : guessed_);  // OFXR replaces an already counted, tracked pair
        if (!named) ++misses_[static_cast<std::size_t>(out.picture->head.miss)];
        return replaced = true;
    };
    bool card_behind = false;  // still at the work of the frame before this one
    const xr::DrawStereo draw = [&](const xr::StereoFrame& frame) {
        card_behind = !out.gpu->retired();
        located = xr::Tracked(frame, true);
        projected_at = frame.display_time;
        projected_epoch = frame.view_epoch;
        reused_image = !frame.image;
        sampled_at = frame.view_epoch == out.source_epoch ? out.source_display : 0;
        const auto lens = LensOf(frame, ports_.separation());
        if (xr::Tracked(frame, false) && (!lens_ || !SameLens(lens, *lens_))) {
            ports_.lens(lens);
            const std::lock_guard lock(report_);
            lens_ = lens;
        }
        std::string ignored;
        out.touch->Update(frame.display_time, out.controllers, ignored); xr::BeginMotion(frame, out.controllers);
        tracked_controllers_ = static_cast<unsigned>(out.controllers.pose.left.grip.tracked) +
                               static_cast<unsigned>(out.controllers.pose.right.grip.tracked);
        const unsigned raw = xr::GunButtons(out.controllers);
        xr::BindMenu(out.controllers, PlayerMenuBinding());  // the panel and scene must see the same press
        const bool menu = out.controllers.input.left.menu, menu_lost = xr::MenuLost(out.controllers);
        NotePicture(*out.panel, GetTickCount64());
        const bool panel_open = out.panel->Follow(out.controllers, out.panel_picture && xr::Tracked(frame, true) ? std::optional(xr::ToEyes(frame.views)) : std::nullopt,
                                                  out.pages, GetTickCount64(), ports_.exploring(),
                                                  out.room_ring.Touched(frame, out.controllers, out.body->TakeMenuTouch(), panel_open_), SceneHasButton(ports_.exploring()));
        NoteSceneButton({.down = menu, .lost = menu_lost, .given = out.controllers.input.left.menu, .scene = SceneHasButton(ports_.exploring())}, GetTickCount64());
        if (ports_.log && panel_open != panel_open_.load()) ports_.log(panel_open ? "VR: panel opened" : "VR: panel closed");
        panel_open_ = panel_open;
        const auto head = core::HeadFromEyes(xr::ToEyes(frame.views));
        const bool eligible = !menu && !panel_open && !flat && out.shown.light == 1 && out.exploring && ports_.exploring() &&
                              out.body->head_taken() && out.drawn.poses;
        out.scope.Follow(eligible && !out.body->gun_lowered() ? out.body->gun_in_hand() : std::uint16_t{}, out.body->sight_model(), ScopedBarrel, out.controllers, frame.display_time, GetTickCount64());
        out.Idle(eligible, head, frame, ports_);
        const bool new_space = frame.view_epoch != out.wrist_epoch || frame.view_tick < out.wrist_now ||
                               frame.view_tick - out.wrist_now > (out.gear.owns_stick() ? core::kWheelGapMs : 150);
        if (new_space) out.ClearWrist(frame.view_tick);
        out.wrist_epoch = frame.view_epoch;
        out.wrist_now = frame.view_tick;
        const bool facing = out.PrepareWrist(eligible && !RoomShown() && !OutOfBody(), xr::Tracked(frame, true), head, GetTickCount64());
        const bool watch = facing && out.panel_picture && !out.scope.looks_far() && (out.wrist_look || out.gear.owns_stick());
        out.ReadWristPages(watch && !new_space, head, frame.view_tick, wrist_trace_);
        out.gear.Follow(watch, out.controllers, GetTickCount64(), ports_.gear, xr::RayOnWheel(out.wrist_screen, out.controllers, render::kWheelSize * core::WristScreen::kPixel), out.pages_input.has_next());
        out.DoWheel(ports_);
        out.cargo_view.Follow(frame, out.controllers, *out.body, eligible && !RoomShown() && !OutOfBody(), !watch && !out.gear.owns_stick() && !out.scope.shown());
        water_cues_ = out.body->water_cues();
        auto ticks = out.TakeTicks();
        if (ports_.felt) {
            const auto requests = out.body->gun_requests();
            const auto& hand = out.controllers.input.right;
            const bool gun_ready = eligible && lens_ && !out.gear.owns_stick() && hand.active && !hand.trigger_inactive &&
                                   (raw & core::gun::kTracked) && (requests & core::gun::kFirearm) &&
                                   !(requests & core::gun::kReloadRequest);
            const auto [left, right] = ports_.felt({gun_ready, !!(raw & core::gun::kRightTrigger),
                                                    !!(requests & core::gun::kFireRequest)});
            ticks = {core::StrongerTick(ticks.left, left), core::StrongerTick(ticks.right, right)};
        }
        const auto fit = PlayerFit();
        const bool smooth = fit.Get(core::FitKey::SmoothTurn) > 0;
        out.vibrator.SetStrength(fit.Get(core::FitKey::Vibration) / 100.0f);
        const auto lean = out.body->lean(frame.view_tick);
        out.vibrator.Give(*out.touch, out.controllers, lean.Over(ports_.motors(frame.view_tick)), frame.view_tick, ticks);
        balance_.Look(lean.side(), lean.strength(), out.body->arms_open());
        if (!out.body->began() && out.controllers.focused && xr::Tracked(frame, true)) {
            const auto now = GetTickCount64();
            out.body->Begin(now, UINT64_MAX - now, ignored, true);
        }
        out.body->SetTurn(static_cast<int>(fit.Get(core::FitKey::TurnDegrees)), fit.Get(core::FitKey::SmoothTurn));
        out.body->SetPictureAge(out.own ? out.own->lead() : 0);
        out.body->SetArmReach(fit.arm_reach()), out.body->SetBoardLean(fit.On(core::FitKey::BoardLean));
        out.body->SetCrouchDepth(fit.Get(core::FitKey::CrouchDepth) / 100), out.body->SetSoonerHands(fit.On(core::FitKey::SoonerHands));
        out.body->SetImmersiveGrenades(fit.On(core::FitKey::ImmersiveGrenades)), out.body->SetClimbWithBoth(fit.On(core::FitKey::ClimbWithBoth));
        out.body->SetManualReload(!fit.On(core::FitKey::AutoReload)), out.body->SetImmersiveClimbing(fit.On(core::FitKey::ImmersiveClimbing));
        out.body->SetLadderPlacement(static_cast<core::LadderPlacement>(fit.Get(core::FitKey::LadderPlacement)));
        out.body->Hold(panel_open);
        if (menu || !out.exploring || flat || !lens_ || out.gear.open()) out.body->PauseCargo();
        out.gap = {};
        const bool active_turn = lens_ && frame.view_serial && !flat && !panel_open && out.controllers.focused && xr::Tracked(frame, true);
        const auto orientation = core::HeadFromEyes(xr::ToEyes(frame.views)).orientation;
        const auto age = active_turn && out.source_display > 0 && out.source_epoch == frame.view_epoch ? std::max<XrTime>(0, frame.display_time - out.source_display) : 0;
        const auto base_lens = lens_.value_or(lens);
        const float heading = out.body->turned();  // of the cycle before
        const auto lens_orientation = smooth && eligible ? core::Multiply(TurnYaw(-heading), orientation) : orientation;
        const auto wide_lens = out.margin.For(out.own != nullptr).Of(base_lens, orientation, lens_orientation, heading, frame.display_time, active_turn, age, generation || out.own,
                                              CloudColumns(eye_width_, eye_height_, EyeScale()));
        if (active_turn) turn_image_.Lens(base_lens, wide_lens);
        if (out.own) out.own->Look({frame.views[0].pose, frame.views[1].pose}, active_turn && out.tracked_source && out.source_epoch == frame.view_epoch && !out.scope.shown());
        const auto drawn_lens = out.scope.Drawn(frame, one_eye::SameField(wide_lens));
        // Publish before Send makes this serial visible to the camera thread.
        if (lens_) RecordEyeLens(frame.view_serial, drawn_lens);
        const bool scene = lens_ && !out.exploring && xr::Tracked(frame, true);  // its camera takes only the head's way from before the screen
        if (scene) PublishSceneHead(HeadOfScene(frame, xr::ToCore(out.plane.pose)));
        const bool turn = !flat && !menu && out.exploring && !out.gear.owns_stick() && !out.pages_input.owns_stick() && !out.cargo_view.owns_stick() && !RoomTurnsThing();
        const auto posture = turn && lens_ && out.shown.light == 1 && ports_.exploring() ?
            LastHeight(QpcSeconds()).Posture() : core::CalibrationPosture::Unknown;
        const auto recenter = out.body->Calibrate(frame, out.controllers, posture, out.panel->PendingRecenter());
        PublishRoomReference(out.body->room_revision());
        const auto& left = out.controllers.input.left;
        out.may_enter = eligible && turn && lens_ && xr::Tracked(frame, true) && !recenter;
        out.NoteEntryPress(out.controllers.focused && left.active && !left.primary_inactive && left.primary);
        const bool sent = lens_ && out.body->Send(frame, out.controllers, turn, out.cargo_view.list());
        if (recenter) out.panel->RecenterResult(*recenter);
        // The mod's own panel and wrist pages count too: whoever reads them stands still.
        out.rest_head.Observe(sent && !flat && out.exploring && ports_.exploring() && out.controllers.focused && xr::Tracked(frame, true), frame);
        RecordGun(frame.view_tick, raw | (lens_ ? out.body->gun_requests() : 0u) | (sent ? core::gun::kHead : 0u) |
                  (panel_open || out.gear.open() ? core::gun::kPanel : 0u), *out.body, flat, out.exploring);
        if (sent) {
            if (out.body->magazines().fresh) ++spare_held_;
            reload_refusal_ = out.body->reload_refusal();
            truck_lever_ = out.body->truck_lever();
            handlebar_ = out.body->handlebar();
            out.Remember(frame, drawn_lens, smooth); record_.Look(frame, smooth ? out.body->turned() : 0);
            if (!flat && xr::Tracked(frame, true)) out.gap.Arm(frame.view_tick);
        } else if (scene) out.Remember(frame, drawn_lens, false);
        // EndFrame resets the cycle. Sample while this display interval is still valid.
        const XrDuration display_period = display_period_ns_ = out.session->display_period();
        GamePairClock().Pulse(display_period, (sent || scene) && !flat && xr::Tracked(frame, true), panel_open);
        out.PlaceScreen(frame, lens), one_eye::PairLasts(1e-9 * static_cast<double>(display_period) * core::RefreshesPerPair(display_period), shares_.busy());
        out.monitor->SetLanguage(fit.language());
        if (!panel_open) out.panel->ui().SetLanguage(fit.language());
        PlaceHud(frame, fit, menu || out.controllers.input.left.menu);
        const auto& right = out.controllers.pose.right.grip;
        const bool aiming = sent && !flat && !panel_open && out.body->sight() && right.tracked && xr::Tracked(frame, true);
        const bool vehicle = !out.entry_line && (out.entry_kind == render::Interaction::Truck ||
                                                 out.entry_kind == render::Interaction::Motorcycle);
        out.ShowPanel(panel_open, aiming, frame, vehicle ? ride_frames_ : site_frames_, wrist_trace_);
        wrist_request_ = out.reader.request();
        wrist_trace_.Loupe(out.reader.tile());
        wrist_observed = true;
        wrist_goal_ = out.goal.state();
        const bool turning = !out.scope.shown() && sent && active_turn && smooth && eligible && turn && sampled_at && out.source_heading && out.drawn.poses &&
                             out.source_lease == ParseHeadId(out.body->head_lease()).value_or(0);
        if (smooth && sent) shown_turn_.Turned(projected_at, out.body->turned());
        const auto held = !turning ? std::nullopt : out.own ? out.own->Turned(out.own->Between(*out.picture)) :
                                                              std::optional(core::EvenTurn::Moment{sampled_at, *out.source_heading});
        if (held) {
            const float even = held->heading + shown_turn_.Of(projected_at, *held);
            const auto to = TurnTargetFor(generation, out.steady.Of(projected_at, out.body->turned()), even);
            out.drawn.projection_turn = turn_image_.Turn(*out.drawn.poses, out.drawn.Shown(), frame.views, held->heading, to, projected_at - held->display);
            if (const auto line = shown_turn_.Shown(projected_at, display_period, turn_image_.given()); !line.empty() && ports_.log) ports_.log(line);
        }
        out.backdrop.Follow(out.drawn, flat || out.scope.shown() ? nullptr : out.source, out.picture ? out.picture->id : 0, out.light());
        if (!frame.image) return drew = true;  // the image drawn last is shown again
        if (!out.source) return false;
        if (!flat && out.shown.light == 1 && out.picture->qpc > 0) {
            const auto elapsed = QpcTicks() - out.picture->qpc;
            const auto rate = QpcFrequency();
            if (elapsed >= 0 && rate > 0) {
                present_to_copy_us_ += static_cast<std::uint64_t>(static_cast<double>(elapsed) * 1.0e6 / static_cast<double>(rate));
                ++measured_pairs_;
            }
        }
        // Use the grips sent with the rendered pair. A cancellation or a second pickup retires the old pair's props.
        const bool show = out.magazines.pickup && !out.scope.shown() && sent && !flat && !menu && !panel_open && !out.gear.open() &&
                          located && out.tracked_source && out.source_epoch == frame.view_epoch && out.exploring &&
                          out.magazines.pickup == out.body->drawn_magazines().pickup && !out.controllers.input.left.menu;
        if (show && out.magazines.fresh && out.magazines.pickup > 1) ++spare_ready_;
        const auto part = out.own && !flat ? out.own->Between(*out.picture) : std::nullopt;
        const auto ahead = out.own && !flat ? out.own->Ahead(*out.gpu, *out.blit, part, out.dense.get()) : std::nullopt;
        const bool queued = out.gpu->Run([&](ID3D12GraphicsCommandList* list) {
            auto& steps = render::OwnSteps();
            steps.Begin(list, out.picture ? out.picture->head.draw_qpc : 0);
            const auto* between = ahead ? *ahead : out.own && !flat ? out.own->Record(list, *out.blit, part, out.dense.get()) : nullptr;
            auto* const image = out.dense ? out.dense->inner() : frame.image;
            made = between != nullptr;
            auto seen = out.drawn;
            if (between && part) {
                seen.poses = out.own->EyesAt(*part, *out.drawn.poses);
                out.drawn.projection_place = {{(*seen.poses)[0].position, (*seen.poses)[1].position}};
            }
            const render::MagazineView props{between && part ? out.own->MagazinesAt(*part) : out.magazines, seen, out.drawn_separation, out.dense != nullptr};
            drew = out.blit->Record(list, between ? *between : *out.source, image, lost, out.light(), fit.Get(core::FitKey::Sharpness),
                                    show ? &props : nullptr, &eye_copy, flat || panel_open ? nullptr : &out.drawn, &frame.border, out.scope.shown());
            steps.Mark("eyes");
            if (drew) record_.Copy(list, image, seen, (between && part ? out.own->HeadingAt(*part) : out.source_heading).value_or(smooth ? out.body->turned() : 0), base_lens, flat ? out.plane.width / out.plane.height : 0);
            steps.Mark("recording");
            if (drew && !between && !flat && !panel_open && !out.scope.shown() && out.shown.light == 1) out.photo.Copy(list, image, seen.fov[0], {eye_copy.width, eye_copy.height});
            if (proof && drew && !flat && !panel_open && !show && !out.scope.shown() && out.last_image.id != out.picture->id &&
                out.shown.light == 1 && out.tracked_source &&
                located && out.source_epoch == frame.view_epoch && out.picture->head.pose_lease == out.source_lease)
                eye_proof_.Record(proof, *list, *queue_.Get(), *out.picture, *image,
                    static_cast<DXGI_FORMAT>(out.session->plan().color_format), eye_copy,
                    {out.picture->id, out.picture->publication, out.picture->head.serial, out.source_lease,
                     frame.view_epoch, out.source_display, frame.display_time, out.picture->qpc}, out.drawn);
            if (drew && out.dense) {
                const auto* detail = out.own && !flat && !out.scope.shown() ? out.own->detail(*out.picture) : nullptr;
                drew = out.dense->Finish(list, frame.image, detail, out.scope.shown() ? std::array<xr::BorderPart, 2>{} : frame.border, lost, flat ? render::kAllOfIt : WindowsOf(out.drawn));
                if (drew && detail) ++own_counts_.middles;
            }
            steps.Mark("finish");
            steps.End(made);
        }, lost);
        drew &= queued; record_.Submitted(queued); out.photo.Submitted(queued, out.gpu->submitted());
        if (generation && drew && !flat) pair_path_.Released(out.picture->head.draw_id, out.picture->qpc, QpcTicks());
        out.last_image = drew && !made ? xr::LastImage{out.picture->id, out.light(), flat} : xr::LastImage{};
        return drew;
    };
    auto* observed = flow ? &flow->runtime : nullptr;
    out.drawn.projection_turn.reset(), out.drawn.projection_place.reset();
    const bool ended = flat ? out.session->RunQuadFrame(draw, out.quad, error, out.overlays, again, observed, out.picture && out.picture->halves)
                            : out.session->RunFrame(draw, error, &out.drawn, again, out.overlays, try_newer, observed);
    late_ends_.Saw(out.session->last_end(), display_period_ns_, card_behind, GetTickCount64());
    if (!lost.empty()) error = lost;
    if (out.own) out.OwnSubmitted(ports_, projected_at, display_period_ns_);
    if (out.own && ended && drew) own_trial_.Shown(made, GetTickCount64());
    const auto wrist_at = GetTickCount64();
    const bool monitor_sent = wrist_observed && out.monitor_ready && ended && drew && error.empty() && !flat && out.shown.light == 1;
    const auto vitals_age = wrist_observed ? out.vitals.Age(wrist_at) : std::nullopt;
    wrist_trace_.Observe(wrist_at - started_, wrist_observed ? out.wrist_block : WristBlock::Tracking,
                         vitals_age,
                         wrist_observed && (out.levels.Visible() || out.levels.condition != core::StaminaState::Unknown), monitor_sent);
    if (!wrist_observed) {
        spray_ = core::SprayState{};
        const bool visible = wrist_seen_.exchange(false);
        wrist_request_ = 0;
        wrist_light_ = 0;
        if (visible) out.ClearWrist(wrist_at);
        wrist_trace_.Loupe(0);
    }
    if (!ended || !error.empty()) ++xr_failures_;
    else if (!drew) ++xr_empty_;
    using Outcome = PairPath::Outcome;
    const auto outcome = !ended || !error.empty() ? Outcome::Failed : !drew ? Outcome::Empty :
                         flat || out.shown.light != 1 ? Outcome::FlatOrFading : Outcome::Stereo;
    std::optional<std::int64_t> pair_gap;
    if (wrist_observed && out.compass.heading()) {
        const bool driver = out.compass.Submitted(wrist_at, outcome == Outcome::Stereo);
        AskForMarks(wrist_at, driver ? CompassRequest::Driver : CompassRequest::Native);
    }
    if (outcome == Outcome::Stereo && !reused_image) {
        if (eye_copy.fresh_eyes == 3) ++spare_pairs_;
        if (eye_copy.empty_eyes == 3) ++empty_pairs_;
    }
    if (proof) eye_proof_.Finish(proof, outcome == Outcome::Stereo && !reused_image);
    if (flow) {
        flow->result = outcome == Outcome::Stereo ? FlowEnd::Stereo : outcome == Outcome::FlatOrFading ? FlowEnd::Flat :
                       outcome == Outcome::Empty ? FlowEnd::Empty : FlowEnd::Failed;
        flow->submitted = {out.last_image.id, out.picture ? out.picture->publication : 0};
        flow->epoch = projected_epoch;
        flow->source_epoch = out.source_epoch;
        flow->lease = out.source_lease;
        flow->display = projected_at;
        flow->tracked = out.picture && located && out.tracked_source && sampled_at > 0 && sampled_at <= projected_at &&
                        out.source_lease && out.picture->head.pose_lease == out.source_lease;
        flow->reused = reused_image;
    }
    pair_path_.Finish(outcome, {made ? out.picture->id : out.last_image.id, out.picture ? out.picture->publication : 0,
                               projected_epoch, projected_at, QpcTicks(), located, reused_image, eye_copy});
    if (GamePairClock().enabled() && !ofxr_clock_ && !out.own) {
        const bool valid = ended && drew && error.empty() && !flat && out.shown.light == 1 &&
                           out.tracked_source && located && !panel_open_ && out.exploring;
        GamePairClock().Adjust(out.cadence.Presented(valid ? out.picture->id : 0, projected_at, sampled_at,
                                                     display_period_ns_.load(), out.source_epoch));
    }
    if (ended && drew && error.empty()) {
        if (out.sight_ready && error.empty() && !flat && out.shown.light == 1) TracedShots().Submitted(out.presented);
        if (monitor_sent && out.levels.Visible()) {
            last_vitals_ = out.levels;
            wrist_trace_.Submitted(WristMonitorSample{out.monitor->language(), wrist_at, vitals_age ? wrist_at - *vitals_age : 0});
            ++vital_frames_;
        }
        if (wrist_observed && out.details_ready && outcome == Outcome::Stereo) {
            const auto& ui = out.panel->ui();
            const auto copy = ui.wrist_detail_copy();
            wrist_trace_.Submitted(WristDetailsSample{ui.language(), wrist_at, out.order_player ? out.order_at : 0,
                                                     out.cargo_player ? out.cargo_at : 0, copy.actions, copy.destinations,
                                                     out.goal_ready, out.cargo});
        }
        if (out.goal_ready && error.empty() && !flat && out.shown.light == 1) ++wrist_goal_frames_;
        projections_.hitches.Step(out.session->TakeLongestStep());
        if (outcome == Outcome::FlatOrFading) projections_.Break(out.projected);
        if (outcome == Outcome::Stereo) pair_gap = projections_.Submit(out.projected, out.picture->id, out.picture->qpc, projected_at,
                                             QpcFrequency(), out.tracked_source && located, display_period_ns_.load(), sampled_at);
        const bool named_pose = out.tracked_source && located && sampled_at > 0 && sampled_at <= projected_at;
        if (out.picture->head.board.exit &&
            out.board.Submit(out.picture->head, flat, out.shown.light, GetTickCount64(), named_pose ? out.source_lease : 0)) {
            const std::lock_guard lock(report_);
            board_presentation_ = out.board;
        }
        if (out.board_return_pending && !flat) {
            if (named_pose && out.picture->head.board.exit == out.board.exit && out.board.stereo) ++board_fast_returns_;
            out.board_return_pending = false;
        }
        ++frames_;
        if (replaced) ++pairs_after_wait_;
        else if (again) ++(flat ? screens_reused_ : repeated_);
        if (out.shown.light == 1) {  // a picture that comes or goes is neither
            NoteReadingFrame(out.reading);
            if (flat && out.picture && out.picture->flat && !out.picture->halves && scene_.ShowedFlat(out.picture->id)) ++scene_flat_;
            if (!flat && !eyes_after_) eyes_after_ = std::max<std::uint64_t>(GetTickCount64() - started_, 1);
            const auto now = flat ? State::Screen : State::Eyes;
            if (state_ != now) {
                Say(now);
                if (ports_.log) {
                    if (now == State::Eyes) ports_.log("VR: showing stereo");
                    else ports_.log(out.exploring ? "VR: showing native screen during exploration" :
                                                   "VR: showing native screen outside exploration");
                }
            }
        }
    }
    if (out.fps.active())
        out.fps.Observe(wrist_at, pairs_.load(), outcome == Outcome::Stereo, !reused_image && made && out.own && !out.own->held_generation(),
                        generation, pair_gap);
    return ended && error.empty();
}

#include "ds2/vr_close.inl"

}  // namespace ds2
