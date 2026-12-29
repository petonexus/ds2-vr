// A reload by hand with the gun's own magazine. The hands say what they did, and the game moves its own pieces and counts its
// own rounds (ds2/hand_magazine.h). Nothing here presses the game's reload button.
#include "core/body_request.h"
#include "core/gun_feel.h"
#include "xr/body_step.h"
#include "xr/motion_log.h"

namespace xr {

using core::MagazinePlace;

constexpr std::uint8_t kReleased = 16, kPressed = 30;  // of a trigger

void BodyFeed::GuardOwnMagazine(Step& s, bool pressed, bool drops) {
    // Where the magazine goes, from the hand that lifts it at the hip to the one that opens at the gun. The game answers a frame
    // or two later, so a wish that shows no effect is said again.
    constexpr std::uint64_t kAgainMs = 150;
    const auto place = own_->place;
    const auto& motion = reload_.motion();
    const auto ask = [&](const char* what) {
        ask_(std::string("gun magazine ") + what);
        own_asked_ = s.located;
    };
    if (motion.seat) {
        if (std::exchange(own_seated_, motion.seat) != motion.seat) ask("seat");
        taking_ = false;
    } else {
        // Out of the gun already, the magazine is in the hand as soon as it closes. In the gun, it falls once the hand has lifted.
        const bool takes = reload_.Carrying(s.located) && (motion.drop || place == MagazinePlace::Out || place == MagazinePlace::Hand);
        const bool other = takes != (place == MagazinePlace::Hand) && place != MagazinePlace::Bolt;
        if (std::exchange(taking_, takes) != takes || (other && s.located - own_asked_ > kAgainMs)) ask(takes ? "take" : "back");
    }

    if (drops && place == MagazinePlace::In && !taking_) {
        ask("drop");
        handled_ = s.located;
    }
    // The bolt waits for the left hand. B lets it go as well, as the catch of a real rifle does.
    const bool waits = place == MagazinePlace::Bolt && s.on_foot && s.vehicle == false;
    if (!waits) bolt_.Reset();
    else if (bolt_.Pull(s.located, s.hands, !s.controllers.input.left.squeeze_inactive) || pressed) {
        ask("bolt");
        if (pressed) handled_ = s.located;
        reload_confirmed_ = {.6f, 30};
    } else {
        if (bolt_.TakeBack()) ask("pull");
        reload_confirmed_ = core::StrongerTick(reload_confirmed_, bolt_.TakeTick());
    }

    // A gun whose bolt waits would seem dead: each pull of the trigger answers with its own dry click and two taps.
    const auto trigger = s.physical_keys.right_trigger;
    const bool pulled = trigger > kPressed && !std::exchange(finger_, true);
    if (trigger <= kReleased) finger_ = false;
    if (pulled && waits) {
        ask_("gun magazine click");
        bolt_answer_ = core::kBoltWaits;
    }

    if (gun_.id && s.vehicle == false && InWorld() && (place != MagazinePlace::In || reload_.Carrying(s.located))) {
        gun_.pull = Pull::Blocked;  // even a held trigger needs a fresh pull once the gun is ready
        s.pad.keys.right_trigger = 0;
    }
}

void BodyFeed::FeelOwnMagazine(MagazinePlace before, std::uint64_t now) {
    if (before == MagazinePlace::In && own_->place == MagazinePlace::Out) {
        reload_confirmed_ = {.32f, 25};
        if (own_->drawn) dropped_ = core::MagazineMotion{.pickup = now, .drop = now, .seat = 1};
    }
    // A pistol has no bolt to pull, so the seat itself ends its reload.
    const bool ready = before == MagazinePlace::Hand && own_->place == MagazinePlace::In && !taking_ && own_seated_;
    if (own_->place != MagazinePlace::Bolt && !ready) return;
    reload_confirmed_ = {.68f, 32};
    reload_refusal_ = "none";
    MarkMotion(motion::Gesture::Reload, motion::Outcome::Confirmed);
}

}  // namespace xr
