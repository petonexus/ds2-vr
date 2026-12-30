// Sends the headset, the controls and both hands of one XR session to the game it draws. The game takes each part through
// a lease of its own, which lasts as long as samples come.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <string>

#include "core/arm_jump.h"
#include "core/board_boost.h"
#include "core/board_jump.h"
#include "core/arm_run.h"
#include "core/body_request.h"
#include "core/bolt_pull.h"
#include "core/breath_press.h"
#include "core/cargo_strike.h"
#include "core/crouch_press.h"
#include "core/ear_pad.h"
#include "core/edge_light.h"
#include "core/stick_chord.h"
#include "core/forearm_guard.h"
#include "core/hand_lead.h"
#include "core/head_anchor.h"
#include "core/head_down.h"
#include "core/hip_draw.h"
#include "core/ladder_aim.h"
#include "core/ladder_climb.h"
#include "core/ladder_length.h"
#include "core/ladder_pull.h"
#include "core/ladder_top.h"
#include "core/lean_pull.h"
#include "core/ledge_pull.h"
#include "core/map_hands.h"
#include "core/mouth_breath.h"
#include "core/pad_lease.h"
#include "core/plant_strike.h"
#include "core/prompt_list.h"
#include "core/punch_motion.h"
#include "core/put_away.h"
#include "core/reload_motion.h"
#include "core/ride_piece.h"
#include "core/run_carry.h"
#include "core/run_press.h"
#include "core/screen_touch.h"
#include "core/spray_hand.h"
#include "core/stance.h"
#include "core/strap_pull.h"
#include "core/tips.h"
#include "core/turn_clock.h"
#include "core/two_hand_aim.h"
#include "core/wheel_action.h"
#include "core/world_buttons.h"
#include "xr/fist_strike.h"
#include "xr/grenade_grip.h"
#include "xr/bar_hold.h"
#include "xr/board_lean.h"
#include "xr/body_moves.h"
#include "xr/charge_hold.h"
#include "xr/pad_sample.h"
#include "xr/placement_triggers.h"
#include "xr/strike_notes.h"
#include "xr/touch_profile.h"
#include "xr/tracked_body.h"

namespace xr {

// Physical input before panel and wheel consumption. Different from the triggers sent to the pad.
unsigned GunButtons(const ControllerFrame& frame);

enum class RideVisor { Hidden, Full, Compact };

class BodyFeed {
public:
    using Ask = std::function<std::string(const std::string& request)>;
    // The game takes back first person just before it opens a menu. Asking again at once would keep the menu shut.
    static constexpr std::uint64_t kRetryMs = 250, kMenuMs = 2000, kLeaseMs = 5000;
    // It also moves its camera into first person, and takes no head until that is over.
    static constexpr std::uint64_t kBlendMs = 300;

    explicit BodyFeed(Ask ask) : ask_(std::move(ask)) {}
    ~BodyFeed() { End(); }
    BodyFeed(const BodyFeed&) = delete;
    BodyFeed& operator=(const BodyFeed&) = delete;

    // Takes the controls, or says why not. The head and the hands need first person with no menu open, so they join
    // whenever the game accepts them. A menu gives first person back to the game. If it was on at the start, or with
    // `first_person`, it is asked for again together with them.
    bool Begin(std::uint64_t now, std::uint64_t duration_ms, std::string& why, bool first_person = false);
    // True when the game took this frame's head, so a picture drawn from now on shows it. While the game has the head, the
    // controls are those of the world (ForTheWorld, then core::WorldButtons). A screen or wheel can reserve the turn stick.
    // The stick of the right hand at the right ear is the D-pad, and in menus that of the left hand at the left ear too. A head that goes down in the room presses the crouch button, and one that
    // comes up again presses it again (core::CrouchPress), as the game's last reply to a head says it is needed.
    bool Send(const StereoFrame& frame, const ControllerFrame& controllers, bool allow_turn = true, bool cargo_list = false);
    bool RefreshHead(const StereoFrame& frame);
    // Update the two neutral references before forwarding head and hand samples. The panel supplies its current
    // request until the matching result arrives. A queued capture emits no result until it applies or is declined.
    std::optional<core::RecenterResult> Calibrate(const StereoFrame& frame, const ControllerFrame& controllers,
                                                  core::CalibrationPosture posture, std::optional<core::RecenterRequest> request);
    std::uint64_t calibration_revision() const { return calibration_revision_; }
    std::uint64_t room_revision() const { return calibration_epoch_ + calibration_revision_; }
    std::uint64_t centred_off_world() const { return centred_off_world_; }  // times that he centred on a menu or a loading screen
    // A menu or a scene that had taken first person is over, so it can be asked for again at once.
    void Return(std::uint64_t now) {
        unstable_ = false;
        stance_.InterruptTurn();
        climb_.Interrupt();
        rope_climb_.Interrupt();
        ladder_.Interrupt();
        ladder_top_.Interrupt();
        ledge_pull_.Interrupt();
        ledge_.reset();
        on_ladder_ = on_rope_ = vertical_rope_ = false;
        ClearWalkingHands();
        InterruptGun();  // a scene can end between two controller samples
        placement_.Interrupt();
        PauseCargo();
        wheel_confirmed_ = false;
        wheel_ = {};
        lever_.LetGo("scene");
        bars_.LetGo("scene");
        board_lean_.Interrupt();
        throttle_ = {};
        first_person_at_ = retry_ = now;
        checking_.clear();
        returning_at_ = head_.id.empty() ? 0 : now;  // the old lease can expire on the very next sample
        if (head_.id.empty()) first_person_since_ = 0;  // the menu may have interrupted the camera blend itself
    }
    void End();
    // Degrees per push or, with a nonzero rate, degrees per second at full travel.
    void SetTurn(int degrees, float rate = 0) { stance_.SetTurn(degrees, rate); }
    float turned() const { return stance_.degrees(); }
    // How far below where the session began the head goes to crouch the player, in metres, from the player's fit.
    void SetCrouchDepth(float metres) { head_down_.SetDepth(metres); }
    void SetArmReach(core::ArmReach reach) {
        if (arm_reach_ != reach) moves_.open_arms = {};
        arm_reach_ = reach;
    }
    void SetImmersiveGrenades(bool on) {
        if (immersive_grenades_ != on) grenade_grip_.Reset();
        immersive_grenades_ = on;
    }
    // The place on an edge that this open hand could take now, in the frame of the grips. Nothing while it has it.
    std::optional<core::EdgeGlow> edge_glow(std::size_t side) const {
        const auto* glow = edge_fades_[side].seen();
        return glow ? std::optional(*glow) : std::nullopt;
    }
    // The left hand has an edge or could take one now, so the watch on that arm waits.
    bool left_at_edge() const { return ledge_pull_.Has(0) || edge_fades_[0].seen(); }
    // Those of both hands in tracking space, where the head is at `head`.
    core::EdgeGlows TrackedGlows(const core::Pose& head) const {
        core::EdgeGlows out{edge_glow(0), edge_glow(1)};
        const auto relative = (out[0] || out[1]) && InWorld() && !held_ && focused_ ? grip_center_.Relative(head) : std::nullopt;
        if (!relative) return {};
        const auto to_tracking = core::TrackingToWorld(head, stance_.OverTheBody(*relative));
        const auto place = [&](core::Vec3 at) { return core::TransformPose(to_tracking, {{}, at}).position; };
        for (auto& glow : out) {
            if (!glow) continue;
            const auto at = place(glow->at);
            glow = core::EdgeGlow{at, place(glow->at + glow->along) - at, glow->light};
        }
        return out;
    }
    // How old a picture is when it is seen, in seconds, where somebody measures it (the mod's own frames).
    void SetPictureAge(float seconds) { picture_age_ = seconds; }
    // What the hand holds, at `pose` now, where it will be when the picture is seen. For what is drawn: the gestures read the hand itself.
    core::Pose Ahead(Hand hand, core::Pose pose) const {
        pose.position = pose.position + hand_leads_[static_cast<std::size_t>(hand)].ahead();
        return pose;
    }
    void SetSoonerHands(bool on) { sooner_hands_ = on; }
    // From the frame of the grips, in which the game's thread says where a held box is, to tracking space, where the head is at `head`.
    std::optional<core::Pose> GripsToTracking(const core::Pose& head) const {
        const auto relative = InWorld() && !held_ && focused_ ? grip_center_.Relative(head) : std::nullopt;
        return relative ? std::optional(core::TrackingToWorld(head, stance_.OverTheBody(*relative))) : std::nullopt;
    }
    void SetClimbWithBoth(bool both) { climbs_with_both_ = both; }  // hands on an edge, before the pull that climbs it
    void SetImmersiveClimbing(bool on) { hands_climb_ = on; }  // no stick on a ladder but off its top, and only its way down on a rope that he hangs from
    void SetLadderPlacement(core::LadderPlacement mode);
    // The dot is drawn in tracking space. Its direction can differ from the current gaze.
    std::optional<core::Quat> HeadLadderPreview() const {
        if (!ladder_sight_ || !placement_.ladder() || !placement_.previewing() || !InWorld() || held_ || !focused_ ||
            !head_center_.reference()) return {};
        return core::Multiply(head_center_.reference()->orientation, ladder_sight_->Orientation());
    }
    // The panel holds the game's controls while it is open, so a head that bends its knees does not press the crouch button.
    // The head is followed all the same, and what it did meanwhile is answered once this is false again, as after a menu.
    void Hold(bool held) {
        held_ = held;
        if (held) {
            board_lean_.Interrupt();
            placement_.Interrupt();
            rope_climb_.Interrupt(); ladder_.Interrupt(); ladder_top_.Interrupt(); ledge_pull_.Interrupt();
            ClearWalkingHands(); InterruptGun(); climb_.Interrupt(); PauseCargo(); lever_.LetGo("panel"); bars_.LetGo("panel"); throttle_ = {};
        }
    }
    // Preserve this edge even if a panel opens and closes without a fresh arm sample.
    void PauseCargo() {
        board_reach_ = {};
        board_piece_.reset();
        if (!arms_.id.empty()) for (auto& hand : pressures_) hand.interrupted = true;
    }
    void OnMenu(core::MenuStick menu) {
        if (menu != menu_) screen_touch_ = {};
        if (menu != core::MenuStick::Analog) {
            ClearWalkingHands(); lever_.LetGo("menu"); bars_.LetGo("menu"); throttle_ = {}; board_lean_.Interrupt();
        }
        menu_ = menu;
    }
    unsigned gun_requests() const; void EndMotion(unsigned gun, bool flat, bool world) const;  // xr/motion_log.h
    bool began() const { return until_ != 0; }
    bool world_buttons() const { return buttons_.world(); }  // the controllers have the world's layout, not a menu's
    bool head_taken() const { return !head_.id.empty(); }  // so the game is in first person
    const std::string& head_lease() const { return head_.id; }  // scopes pose serials to this camera lease
    bool sight() const { return sight_ && !held_ && InWorld() && !arms_.id.empty() && !pad_.id.empty(); }
    std::uint16_t sight_model() const { return sight() ? gun_.id.value_or(0) : 0; }
    std::uint16_t gun_in_hand() const { return InWorld() && !held_ ? gun_.id.value_or(0) : 0; }
    // The gun is being reloaded, cannot be used for longer than a moment, or is an empty one with a scope: its circle would hide
    // the hands and the belt.
    bool gun_lowered() const { return gun_lowered_; }
    bool current_grip() const { return current_grip_; }  // the game accepted this pose, not just a previous one at this tick
    std::optional<core::Pose> PlacementAim(const core::Pose& aim) const {
        if (!InWorld() || held_ || !focused_ || !placement_.previewing()) return {};
        const auto relative = grip_center_.Relative(aim);
        return relative ? std::optional(stance_.OverTheBody(*relative)) : std::nullopt;
    }
    // While a hand strikes down to plant something: the aim from before, which the game goes on with, in the same frame. While both
    // hands hold a ladder: theirs.
    const std::optional<core::Pose>& kept_aim() const { return plant_.kept() ? plant_.kept() : two_hands_.aim(); }
    // `ladder.both`: closing both hands shows the ladder, they give it its direction, and opening both lays it (issue 153). It goes with
    // its one use, in body_two_hands.cpp, after the maintainer approves them.
    static inline const std::atomic<double>* lay_by_both = nullptr;
    // `ladder.left`: the left hand alone does the same, closed on the ladder that the right one carries.
    static inline const std::atomic<double>* lay_by_left = nullptr;
    // `ladder.top`: at the last bar, with rock before him, both hands pulled down take the jump (issue 99). Not seen in the game yet.
    static inline const std::atomic<double>* top_by_pull = nullptr;
    const core::Magazines& magazines() const { return magazines_; }
    // What to draw: the pair of a reload under way, or else the spare that waits at the hip.
    const core::Magazines& drawn_magazines() const { return magazines_.pickup ? magazines_ : spare_; }
    const char* reload_refusal() const { return reload_refusal_; }  // why the last pickup or seating stopped, or "none"
    std::array<bool, 2> carries() const { return {hand_uses_[0] == core::HandUse::Cargo, hand_uses_[1] == core::HandUse::Cargo}; }
    // The left hand carries cargo or closes beside a free case, so its wrist is not being shown.
    bool left_hand_full() const {
        return hand_uses_[0] == core::HandUse::Cargo || (near_cargo_[0] && pressures_[0].grip);
    }
    core::LeverState truck_lever() const { return lever_.state(); }
    core::BarState handlebar() const { return bars_.state(); }
    void SetManualReload(bool on, bool physical = false) {
        manual_reload_ = on;
        physical_reload_ = on && physical;
    }
    // The side that the load pulls him to, while nothing else has the hands.
    core::LeanPull lean(std::uint64_t now) const { return held_ || !InWorld() || arms_.id.empty() || !lean_.Fresh(now) ? core::LeanPull{} : lean_; }
    bool arms_open() const { return moves_.open_arms.holding(); }
    std::uint64_t water_cues() const { return water_cues_; }
    bool unstable() const { return unstable_ && !held_ && InWorld() && !arms_.id.empty(); }
    bool shows_interface() const { return focused_ && !held_ && InWorld() && ears_.marks(); }
    // Enabled while the walking compass is on screen. Recheck the native offer on every sample of the tap.
    void SetCompassMark(bool (*offer)(bool first)) {
        compass_.offer = offer;
        if (!offer) compass_.armed = false, compass_.press = {};  // keep an owned trigger until it opens
    }
    // A camera can outlast a delayed arms reply. A generic riding action needs no known model for either display.
    void SetRideVisor(bool full, bool camera, bool can_mark) {
        full_visor_ = full;
        ride_camera_ = camera;
        can_mark_ = can_mark;
    }
    RideVisor ride_visor() const {
        if (!shows_interface() || (!ride_camera_ && !carrier_ && vehicle_ != true)) return RideVisor::Hidden;
        return full_visor_ ? RideVisor::Full : RideVisor::Compact;
    }
    // Observe the D-pad gesture without consuming the stick or generating a button.
    bool at_menu_ear() const { return focused_ && !held_ && !InWorld() && (ears_.at_left_ear() || ears_.at_right_ear()); }
    // Whether the game takes the breath now, so a closed hand at the mouth may hold it.
    void SetBreathOpen(bool open) { breath_open_ = open; }
    // The wheel of items over the watch: the finger that points at it touches no watch. And how far the right hand is still closed on what
    // it took there.
    void SetWheel(bool open, float fist) { wheel_open_ = open, wheel_fist_ = fist; }
    // The thing that the tutorial could tell him of at this moment, and what his hands did of its tips since the last call.
    std::optional<core::Taking> taken() const;
    core::Deeds TakeDeeds() { return {deeds_.doing, std::exchange(deeds_.did, 0)}; }
    std::size_t liked() const { return liked_; }  // 0 left, 1 right
    bool spray_held() const { return focused_ && !held_ && InWorld() && armed_ && spray_.has_value(); }
    core::SprayState spray_state() const {
        if (!spray_held()) return {};
        auto state = spray_status_;
        state.held = true;
        state.self = *spray_;
        state.grip = spray_grip_;
        state.at = spray_at_ ? static_cast<int>(*spray_at_) : -1;
        return state;
    }
    // What the spray in the closed right hand points at.
    std::optional<core::SprayAt> spray_at() const { return !focused_ || held_ || !InWorld() ? std::nullopt : spray_at_; }
    void SetFlatScreen(bool up) { flat_screen_ = up; }  // a menu, the map or a scene stands there instead of both eyes
    bool hears_screen() const { return flat_screen_ && focused_ && !held_ && !InWorld() && menu_ != core::MenuStick::Changing; }
    void GiveCanteen() { moves_.drink.Give(); }  // he chose it in that wheel
    void PressAction(core::ActionPress press) { moves_.action.Begin(press); }  // and this. On foot only, or not at all
    // The game's last word: this hand holds nothing, and nothing is near to take.
    bool hand_free(std::size_t side) const {
        return InWorld() && !held_ && !armed_ && !grenade_ && !near_cargo_[side] &&
               (hand_uses_[side] == core::HandUse::Free || hand_uses_[side] == core::HandUse::Strap);
    }
    // He closed his hand on the canteen a moment ago, and it is empty.
    bool canteen_dry(std::uint64_t now) const { return moves_.dry_at && now >= moves_.dry_at && now - moves_.dry_at < 1500; }
    // What the game's button for using something would do now, for a hand that reaches out and closes, and whether one does.
    void SetUseOffer(core::UseOffer offer, std::uint64_t truck = 0) { use_offer_ = offer; truck_target_ = truck; }
    // All that the game offers on X, Y and B, for a hand that picks one of them. Nothing leaves the hand with the X above.
    void SetPrompts(const std::optional<core::PromptList>& prompts) { prompts_ = prompts; }
    const core::PromptPick& prompt_pick() const { return moves_.pick; }
    void SetCollects(bool offered) { collects_ = offered; }  // a press of Y would collect now, and could do nothing else
    void SetRidePiece(bool beside) { ride_piece_ = beside; }  // a case beside the board or the motorcycle that A would take
    void SetBoardPiece(std::optional<core::BoardPiece> piece) { board_piece_ = piece; }
    bool TakeMenuTouch() { return std::exchange(menu_touched_, false); }  // a finger on the watch asked for the game's menu
    // What the game says of taking the vehicle beside him apart, and how much of the hold it has counted.
    void SetTakeApart(core::HoldOffer offer, std::optional<float> share) { apart_ = offer, apart_share_ = share; }
    bool apart_refused() const { return chord_.purpose() == core::HoldOffer::Refused; }  // he holds both sticks, for nothing
    bool uses_offer() const { return (moves_.pressed & core::kPadX) != 0; }
    // What the game says of the player's run now, or nothing outside the ordinary walk.
    void SetRun(std::optional<core::RunWord> word) { run_word_ = word; }
    // What the game says of the turbo of the board under him, or nothing off the board.
    void SetBoardTurbo(std::optional<core::BoostWord> word) { turbo_word_ = word; }
    void SetBoardLean(bool enabled) {
        if (enabled != lean_enabled_) board_lean_ = {};
        lean_enabled_ = enabled;
    }
    // Whether the player runs now because his arms do. A run by the click of the stick is not theirs.
    bool arms_run() const { return run_pushed_ && (arm_run_.running() || run_carry_.on() || moves_.keeps_run) && run_word_ && run_word_->running; }
    // Keep the stronger pulse on each hand, including reload travel and catching the cab lever or the handlebar.
    PerHand<core::Tick> TakeTicks() {
        const auto [left, right] = ears_.TakeTicks();
        const auto taken = [](bool click) { return click ? core::Tick{.35f, 25} : core::Tick{}; };
        const bool left_bar = bars_.TakeClick(0), right_bar = bars_.TakeClick(1), right_rung = ladder_.TakeClick(1);
        const auto lever = taken(lever_.TakeClick() || right_bar || right_rung);
        const auto reload = core::StrongerTick(reload_.TakeTick(), std::exchange(reload_confirmed_, {}));
        const auto walking = std::exchange(walking_ticks_, {});
        const auto apart = std::exchange(apart_tick_, {});
        auto touch = fist_strike_.TakeTouches();
        const auto screen = screen_touch_.TakeTick();
        for (auto& tick : touch) tick = core::StrongerTick(tick, screen);
        return {core::StrongerTick(core::StrongerTick(core::StrongerTick(core::StrongerTick(touch[0], apart), walking[0]), taken(left_bar || ladder_.TakeClick(0))), core::StrongerTick(core::TickOf(left), reload)),
                core::StrongerTick(core::StrongerTick(core::StrongerTick(touch[1], apart), walking[1]), core::StrongerTick(core::StrongerTick(core::TickOf(right), lever), std::exchange(bolt_answer_, {})))};
    }

private:
    bool InWorld() const { return head_taken() && menu_ == core::MenuStick::Analog; }
    bool InRoom() const { return head_taken() && menu_ == core::MenuStick::Room; }
    bool FirstPersonGoesOn() const { return menu_ == core::MenuStick::Analog || menu_ == core::MenuStick::Room; }
    struct Lease {
        const char* command;
        std::string id;  // empty when not held
    };
    std::string Take(Lease& lease, std::uint64_t now);
    std::string Give(Lease& lease, const std::string& request);
    void Stand(core::HeadSample& head, core::GripSample& grips, core::PadSample& pad, bool both_active, bool allow_turn,
               std::int64_t display_time);
    // One Send, in the order it calls them. Each gesture has a file of its own: body_hands, body_run, body_reload, body_climb,
    // body_ride and body_head. What they share is a Step, in body_step.h.
    struct Step;
    bool Read(Step& s, bool allow_turn);
    void GrabMap(Step& s);
    std::optional<float> EarSqueeze(const Step& s) const;
    void PullStraps(Step& s);
    void RaiseArms(Step& s);
    void HoldMagazine(Step& s);
    void Run(Step& s);
    void Move(Step& s, bool cargo_list);
    void PressRun(Step& s);
    void TouchWatchOffFoot(const Step& s, const std::optional<core::Pose>& head);
    void TouchWatchOnScreen(Step& s);
    void PressMoves(Step& s) const;
    void OpenRunningHands(Step& s) const;
    void Strike(Step& s);
    void NoteStrokes(const Step& s);
    void LiftMagazine(Step& s);
    void Swing(Step& s);
    void TakeLeases(Step& s);
    void Plan(Step& s);
    void SendPad(Step& s);
    void SendArms(Step& s);
    void RideZipline(Step& s);
    void ReadRide(Step& s);
    void ReadRideMark(Step& s);
    void PressCompassMark(Step& s);
    void NoteDeeds(const Step& s);
    void Did(core::Taken what, std::string_view tip) { deeds_.did |= core::LessonBit(what, tip); }
    void Climb(Step& s);
    void PullRope(Step& s, bool calm);
    bool HoldLadder(Step& s, bool calm);
    bool JumpOffTheTop(Step& s, bool calm);
    bool HandsCanClimb(const Step& s) const;
    void PullLedge(Step& s);
    void HoldEdge(Step& s, bool aims);
    void QuietEdge(Step& s);
    // With something out: a hand has pulled at an edge, so it goes away and neither aims nor throws. And the right hand closes at
    // one, which may still become either.
    bool EdgeTakesOver() const { return (armed_ || grenade_) && ledge_pull_.PutsAway(); }
    bool EdgeOrAim() const { return (armed_ || grenade_) && ledge_pull_.Weighs(); }
    void Drive(Step& s);
    void DriveBars(Step& s);
    void Press(Step& s);
    void PressRide(Step& s);
    void PressStraps(Step& s);
    void PressGuard(Step& s);
    void Throttle(Step& s);
    void JumpBoard(Step& s);
    void GuardGun(Step& s);
    void Spray(Step& s, const HandInput& right);
    bool Own() const { return own_ && manual_reload_ && hand_fed_; }  // the gun's own magazine comes and goes with the hands
    void GuardOwnMagazine(Step& s, bool pressed, bool drops);
    void FeelOwnMagazine(core::MagazinePlace before, std::uint64_t now);
    void FeelCrate(const Step& s);
    void PressStrikes(Step& s);
    void KeepPlantAim(Step& s);
    bool TriggerLadder() const { return placement_.ladder() && ladder_mode_ != core::LadderPlacement::Immersive; }
    void AimLadder(Step& s);
    void AimWithBoth(Step& s, const std::optional<core::Pose>& own);
    void DrawOnLadder(core::GripSample& drawn) const;
    void LayWithBoth(Step& s, core::PadKeys& trigger);
    std::uint16_t PickPrompt(const Step& s, const std::optional<core::Pose>& head, const std::optional<core::FloorAxes>& axes,
                             core::SignHands hands, bool rests);
    void PressPlant(Step& s, core::PadKeys& trigger, const std::optional<core::BuildEquipment>& tool);
    void ForgetPlant();
    void StretchLadder(Step& s, const std::optional<core::BuildEquipment>& tool);
    void RequestReload(Step& s);
    void Remember(Step& s);
    void ShowMagazines(Step& s, const std::optional<core::ReloadTarget>& previous_gun);
    void ConfirmReload(Step& s);
    bool SendHead(Step& s);
    core::HeadSample CameraHead(const StereoFrame& frame, core::HeadSample head) const;
    void InterruptGun();
    void FollowHands(const Step& s);
    bool Aims(unsigned requests) const;  // or throws
    bool Reaches(std::size_t side) const;
    void LeadHands(const Step& s, core::GripSample& drawn) const;
    void ShowSpare(const StereoFrame& frame, const ControllerFrame& controllers, std::uint64_t located, bool possible);
    void ClearWalkingHands();
    void FeelWalking(std::string_view arms, const std::array<bool, 2>& tracked, std::uint64_t now);
    void ResetCalibration();
    void AimRight(const std::string& arms, const HandInput& right, bool tracked, bool paused, bool duplicate, core::PadSample& pad,
                  bool support_released);
    void HoldCharge(Step& s, const HandInput& right);  // the last word on the triggers of a gun that charges

    Ask ask_;
    Lease pad_{"pad xr", {}}, head_{"head", {}}, arms_{"arms", {}};
    std::uint64_t until_ = 0, retry_ = 0, first_person_at_ = 0, first_person_since_ = 0, retake_at_ = 0;
    std::uint64_t returning_at_ = 0;
    std::string checking_;  // a just-expired lens, never used to send a pose
    enum class LensOwner { Ordinary, Board, Startup };
    LensOwner checking_owner_ = LensOwner::Ordinary;
    std::uint64_t check_at_ = 0, check_epoch_ = 0;
    bool first_person_ = false;
    std::array<bool, 2> near_cargo_{};  // the hands that the game last said are near a free piece
    std::array<bool, 2> cargo_prompt_{};  // the hands that the game itself last offered a piece to, a loaded one too
    bool armed_ = false;                // whether the game last said that a weapon is out
    bool aiming_ = false;               // and that the left hand holds it
    unsigned requests_ = 0;
    bool sight_ = false;                // the game confirmed aim on a tracked firearm in this frame
    bool current_grip_ = false;
    bool unstable_ = false;             // the same accepted tick reported the balance alert
    enum class Pull { Blocked, Open, Native, Waiting, Assisted };
    struct GunControl {
        std::optional<std::uint16_t> id;
        bool grip_open = false, grip_held = false;
        Pull pull = Pull::Blocked;
        std::uint64_t last = 0, started = 0, aimed = 0;
    } gun_;
    ChargeHold charge_;
    bool gun_lowered_ = false;
    std::optional<std::uint64_t> unready_since_;
    std::optional<std::uint16_t> grenade_;
    bool grenade_away_ = false, grenade_back_ = false;  // the one that comes back by itself: in the air, and just back
    GrenadeGrip grenade_grip_;
    // After a grenade has left the hand: since when it is empty, and whether the grip was open meanwhile.
    struct Emptied { std::uint64_t since; bool opened; };
    std::optional<Emptied> hand_emptied_;
    bool immersive_grenades_ = false;  // the player's choice: throw with the arm, not with the game's arc
    PlacementTriggers placement_;
    core::LadderPlacement ladder_mode_ = core::LadderPlacement::Immersive;
    std::optional<core::LadderSight> ladder_sight_;
    core::PlantStrike plant_;
    std::uint64_t plant_landed_ = 0, plant_pressed_ = 0;  // when its stroke ended, and when the trigger went down for it
    bool plant_accepted_ = false;                          // the last word of the game on the spot
    core::LadderLength ladder_length_;
    core::TwoHandAim two_hands_;
    std::optional<core::Pose> left_on_ladder_;  // where the left glove closed on it, in the axes of the right hand
    bool both_raise_ = false;  // they have the preview up, without the trigger
    std::uint64_t armed_at_ = 0;        // when it last said either: a reply that says nothing keeps it a while
    core::HeadCenter head_center_;
    core::GripCenter grip_center_;
    std::array<core::HandLead, 2> hand_leads_;
    float picture_age_ = 0;
    std::array<std::optional<core::Pose>, static_cast<std::size_t>(core::CalibrationPosture::Count)> posture_references_;
    std::optional<core::Pose> room_reference_;
    core::CalibrationPosture prior_posture_{}, active_reference_{};
    struct PendingCalibration {
        core::Pose reference;
        std::uint64_t captured_at;
        std::uint64_t id;
    };
    std::optional<PendingCalibration> pending_calibration_;
    std::uint64_t recenter_seen_ = 0;
    std::uint64_t calibration_epoch_ = 0, calibration_origin_ = 0, calibration_serial_ = 0, calibration_tick_ = 0;
    std::uint64_t calibration_revision_ = 0, centred_off_world_ = 0;
    bool calibration_hands_ = false, skip_calibration_frame_ = false;
    std::array<core::ThrowMotion, 2> motion_{};
    struct Pressure {
        bool grip = false, trigger = false, interrupted = false, struck = false;
        std::uint64_t asked = 0;  // when a crate strike was last asked for
        // The game leaves its basic action for the blow. Without that it never took the request, and the hand is free to throw.
        void Begun(std::uint64_t now) { struck |= asked && now - asked <= 300; }
    };
    std::array<Pressure, 2> pressures_{};
    std::array<std::uint64_t, 2> losses_{};
    std::optional<bool> vehicle_;  // last confirmed ride, or the current on-foot report
    bool full_visor_ = true, ride_camera_ = false, carrier_ = false, can_mark_ = false;
    bool visor_armed_ = false, visor_holds_x_ = false;
    core::ActionHold visor_press_;
    struct {
        bool (*offer)(bool first) = nullptr;
        core::ActionHold press;
        bool armed = false, holds = false;
    } compass_;
    std::uint64_t vehicle_at_ = 0;  // a missing report never renews the ride
    bool wheel_confirmed_ = false;
    std::array<bool, 2> vehicle_pedal_blocked_{};
    HandWheel wheel_;
    TruckLever lever_;
    BarHold bars_;
    MotorcycleThrottle throttle_;
    bool truck_ = false, motorcycle_ = false;
    bool may_fire_ = false, ride_fires_ = false;  // the right stick has been let up since he got on, and is down for the ride's Fire
    bool fists_ = false;  // the game says both hands are free, or a finger is on a strap: a fist may strike
    core::PunchMotion punch_;
    FistStrike fist_strike_;
    std::optional<core::CargoHold> strike_piece_;
    core::CargoStrike cargo_strike_;
    bool crate_swung_ = false;      // the last frame asked the game for a blow with a crate
    std::uint64_t crate_at_ = 0;    // when it did last, for as long as the hand may still feel it
    StrikeNotes strike_notes_;
    core::HipDraw hip_;
    core::LadderPull climb_;
    core::RopeClimb rope_climb_;
    bool hands_climb_ = false;
    core::LadderClimb ladder_;
    core::LadderTop ladder_top_;
    core::LedgePull ledge_pull_;
    core::FingerWait finger_wait_;
    bool finger_waits_ = false;
    std::array<core::EdgeFade, 2> edge_fades_{};
    bool edge_lit_ = false;  // an edge that the game offers now lights up for an open hand
    bool climbs_with_both_ = false;
    core::PutAway put_away_;       // of what is out, for a hand on an edge and after the last grenade
    core::GunShape gun_shape_ = core::GunShape::Long;  // of the last gun that was ready
    bool grenades_spent_ = false;  // the last word of the game: the grenade it has out is none
    std::optional<core::Ledge> ledge_;  // the last word of the game on an edge before the player
    bool on_ladder_ = false, on_rope_ = false, vertical_rope_ = false;
    bool near_top_ = false;  // of the ladder that he is on
    bool backpack_ = false;
    std::optional<bool> spray_;  // the coating spray is out, by the last reply that named what is in the hand: on himself, or ahead
    core::SprayHand spray_hand_;
    bool spray_grip_ = false;
    core::SprayState spray_status_{};
    std::optional<core::SprayAt> spray_at_;
    std::array<core::HandUse, 2> hand_uses_{};
    std::array<bool, 2> at_straps_{};
    bool sooner_hands_ = false;
    std::array<core::StrapPull, 2> straps_{};
    core::ForearmGuard forearms_;
    std::array<bool, 2> shielding_{};  // the hands whose trigger the raised arms hold
    std::uint64_t shielded_at_ = 0;
    std::array<core::Tick, 2> walking_ticks_{};
    std::optional<std::size_t> correction_;
    core::LeanPull lean_;
    core::WaterLevels water_;
    std::uint64_t water_tick_ = 0, water_cues_ = 0;
    bool on_zipline_ = false;
    bool zipline_down_ = false;
    unsigned zipline_grips_ = 0;  // hands still squeezing when the ride ended
    std::optional<core::ReloadTarget> magazine_;
    core::ReloadMotion reload_;
    core::Magazines magazines_, spare_;
    core::Hips hips_;
    std::optional<core::MagazineMotion> dropped_;  // the one that B let fall
    std::uint64_t emptied_ = 0;                    // when the drawn empty of this reload fell: there is never a second
    bool refilled_ = true;                         // a magazine has gone in since
    bool unloaded_ = false;                        // B took the drawn magazine out, and none has gone in since
    std::optional<std::uint64_t> handled_;         // when a magazine last went in, or B last did something to the gun
    std::optional<core::OwnMagazine> own_;  // the game's last word on the gun's own magazine
    core::BoltPull bolt_;
    core::Tick bolt_answer_{};              // of a trigger pulled while the bolt waits
    bool finger_ = false;                   // the trigger is down, as far as that answer goes
    bool taking_ = false;                   // the hand has asked for the fresh one and has not given it up
    std::uint64_t own_asked_ = 0, own_seated_ = 0;
    const char* reload_refusal_ = "none";
    bool manual_reload_ = false, physical_reload_ = false, ejecting_ = false, left_closed_ = false;
    bool hand_fed_ = false;  // the gun in the hand takes its magazine from the hip, by the game's last word on it
    bool drum_ = false;      // it is a revolver, with nothing for a hand to show
    bool long_fed_ = true;   // and it is a long one: a pistol's is drawn smaller
    core::Tick reload_confirmed_{};
    struct ReloadReply {
        std::uint64_t deadline = 0;  // identifies the short pad press, including all its samples
        std::uint64_t sent = 0;
        std::uint16_t weapon = 0;    // outstanding until observed in the native reload state
    } reload_reply_;
    // A confirmed native reload retires the input recognizer immediately. Finish only the already-released visuals.
    struct Seating {
        core::MagazineMotion motion;
        core::ReloadTarget target;
        std::uint64_t last;
    };
    std::optional<Seating> seating_;
    core::Stance stance_;
    core::TurnClock turn_clock_;
    core::EarPad ears_;
    core::MapHands map_hands_;
    bool map_two_ = false;  // the map is up and two hands could move it
    core::StickChord chord_;
    core::HoldPulse apart_pulse_;
    core::HoldOffer apart_ = core::HoldOffer::None;
    std::optional<float> apart_share_;
    core::Tick apart_tick_{};
    core::MouthBreath breath_;
    core::BreathPress breath_press_;
    bool breath_open_ = false;
    core::ArmRun arm_run_;
    core::RunPress run_press_;
    core::ArmJump arm_jump_;
    core::BoardJump board_jump_;
    core::BoardReach board_reach_;
    std::optional<core::BoardPiece> board_piece_;
    core::BoardBoost board_boost_;
    BoardLean board_lean_;
    bool lean_enabled_ = false;
    std::optional<core::BoostWord> turbo_word_;
    bool board_ = false;  // the last accepted report says the board
    core::RunCarry run_carry_;
    BodyMoves moves_;
    core::ArmReach arm_reach_;
    core::Deeds deeds_;                   // for the tutorial
    std::optional<std::uint64_t> b_at_;   // when his own B was last down, for the reload that it asks for
    std::array<bool, 2> carried_{};       // the hands that had a box in the last frame, and so in the one in which they let it go
    std::size_t liked_ = 0;  // the hand of the last like that was asked for
    bool menu_touched_ = false, wheel_open_ = false;
    float wheel_fist_ = 0;
    core::ScreenTouch screen_touch_;
    bool flat_screen_ = false;
    core::UseOffer use_offer_ = core::UseOffer::None;
    std::uint64_t truck_target_ = 0;
    std::optional<core::PromptList> prompts_;
    bool collects_ = false, ride_piece_ = false;
    std::optional<core::RunWord> run_word_;
    bool run_pushed_ = false;  // the left stick asks to go somewhere
    std::uint64_t on_foot_at_ = 0;
    core::WorldButtons buttons_;  // what the controllers' buttons are in the world on foot
    bool focused_ = false;        // whether the headset gives the controllers to this program
    core::HeadDown head_down_;
    core::CrouchPress crouch_;
    std::optional<bool> crouched_;  // what the game said of the player's crouch in its last reply to a head
    bool stick_crouch_ = false;     // the stick held the crouch button down in the last frame
    bool placement_down_ = false;  // a downward push made during preview needs a tracked release
    bool held_ = false;             // the panel holds the controls: see Hold
    core::MenuStick menu_ = core::MenuStick::Analog;
    std::uint64_t centred_ = 0, last_ = 0;
};

}  // namespace xr
