#include "xr/motion_log.h"

#include <windows.h>

#include "xr/body_feed.h"
#include "xr/convert.h"

namespace xr {

MotionLog* MotionLog::current = nullptr;
std::atomic<const char*> MotionLog::status = "off";

namespace {
using motion::Record;

motion::Place ToPlace(const core::Pose& pose) {
    const auto& [q, p] = pose;
    return {p.x, p.y, p.z, q.x, q.y, q.z, q.w};
}

// Only the XR thread touches these.
Record g_frame{};
std::uint32_t g_number = 0, g_marks = 0;
bool g_open = false;
}  // namespace

bool MotionLog::Push(const Record& record) {
    if (!active()) return false;
    const auto head = head_.load(std::memory_order_relaxed);
    if (head - tail_.load(std::memory_order_acquire) >= kRing) {
        ++dropped_;
        return false;
    }
    (*ring_)[head % kRing] = record;
    head_.store(head + 1, std::memory_order_release);
    return true;
}

std::uint32_t MotionButtons(const ControllerFrame& frame) {
    std::uint32_t bits = frame.focused ? 1u << 31 : 0;
    const auto hand = [&](const HandInput& in, const ControllerPoses& pose, int at) {
        const bool said[]{in.primary, in.secondary, in.stick_click, in.menu, in.thumb_touch, in.active, in.trigger_inactive,
                          in.squeeze_inactive, pose.grip.valid, pose.grip.tracked, pose.aim.valid, pose.aim.tracked};
        for (const bool bit : said) bits |= static_cast<std::uint32_t>(bit) << at++;
    };
    hand(frame.input.left, frame.pose.left, 0);
    hand(frame.input.right, frame.pose.right, 12);
    return bits;
}

void BeginMotion(const StereoFrame& frame, const ControllerFrame& controllers) {
    g_open = MotionLog::current && MotionLog::current->active();
    if (!g_open) return;
    g_marks = 0;
    g_frame = {};
    g_frame.number = g_number++;
    g_frame.view_flags = static_cast<std::uint32_t>(frame.view_flags);
    g_frame.display_time = frame.display_time;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    g_frame.qpc = now.QuadPart;
    g_frame.tick_ms = frame.view_tick;
    g_frame.head = ToPlace(core::HeadFromEyes(ToEyes(frame.views)));
    const auto hand = [](const HandInput& in, const ControllerPoses& pose) {
        return motion::Arm{ToPlace(pose.grip.pose), ToPlace(pose.aim.pose), in.trigger, in.squeeze, in.stick_x, in.stick_y};
    };
    g_frame.hands = {hand(controllers.input.left, controllers.pose.left), hand(controllers.input.right, controllers.pose.right)};
    g_frame.buttons = MotionButtons(controllers);
}

void MarkMotion(motion::Gesture gesture, motion::Outcome outcome, motion::Reason reason) {
    if (!g_open) return;
    if (g_marks < g_frame.marks.size()) g_frame.marks[g_marks++] = {gesture, outcome, reason, 0};
    else ++g_frame.lost_marks;
}

void MarkStroke(motion::Gesture gesture, bool asked, bool taken, motion::Reason refused) {
    using motion::Outcome;
    if (asked) MarkMotion(gesture, taken ? Outcome::Accepted : Outcome::Refused, taken ? motion::Reason::None : refused);
}

void MarkGestures(bool punch, bool recall, bool cargo, bool cargo_taken, bool reload, bool reload_taken, bool bare_hands) {
    using motion::Gesture, motion::Reason;
    MarkStroke(Gesture::Punch, punch, bare_hands, Reason::HandsNotFree);
    MarkStroke(Gesture::Recall, recall, bare_hands, Reason::HandsNotFree);
    MarkStroke(Gesture::CargoStrike, cargo, cargo_taken, Reason::OtherCargo);
    MarkStroke(Gesture::Reload, reload, reload_taken, Reason::OtherWeapon);
}

void EndMotion(unsigned gun, std::uint32_t state, std::uint32_t uses, float turned) {
    if (!g_open) return;
    g_open = false;
    g_frame.gun = gun;
    g_frame.state = state;
    g_frame.uses = uses;
    g_frame.turned = turned;
    MotionLog::current->Push(g_frame);
}

void BodyFeed::EndMotion(unsigned gun, bool flat, bool world) const {
    using namespace motion;
    std::uint32_t state = 0;
    const auto set = [&](bool on, State bit) { if (on) state |= bit; };
    set(head_taken(), kFirstPerson);
    set(InWorld(), kExploring);
    set(menu_ != core::MenuStick::Analog, kMenu);
    set(held_, kHeld);
    set(armed_, kArmed);
    set(aiming_, kAimHeld);
    set(vehicle_ == true, kRiding);
    set(wheel_confirmed_, kDriving);
    set(on_zipline_, kZipline);
    set(on_ladder_, kLadder);
    set(on_rope_, kRope);
    set(near_cargo_[0], kNearLeft);
    set(near_cargo_[1], kNearRight);
    set(hand_uses_[0] == core::HandUse::Cargo || hand_uses_[1] == core::HandUse::Cargo, kCargoHeld);
    set(backpack_, kBackpack);
    set(grenade_.has_value(), kGrenade);
    set(placement_.previewing(), kPlacing);
    set(magazine_.has_value(), kMagazineTarget);
    set(magazines_.fresh.has_value(), kSpareInHand);
    set(unstable_, kUnstable);
    set(crouched_ == true, kCrouched);
    set(flat, kFlat);
    set(world, kWorldPicture);
    set(fists_, kFreeFists);
    set(moves_.clung, kClung);
    set(moves_.shake.Pressing(), kShakes);
    set(lean_.side() == 0, kPullsLeft);
    set(lean_.side() == 1, kPullsRight);
    set(arms_open(), kOpenArms);
    const auto uses = static_cast<std::uint32_t>(hand_uses_[0]) | static_cast<std::uint32_t>(hand_uses_[1]) << 8;
    xr::EndMotion(gun, state, uses, turned());
}

}  // namespace xr
