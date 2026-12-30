// With a hand grenade ready, the right grip aims, as the left trigger does for the base game, and the right trigger throws.
// The left hand stays free. With the immersive throw the grip aims without the arc, and the opening hand throws.
// Either one asks the game for its own throw: aim, then fire until the game starts on it, then aim alone until the grenade
// has left the hand. Without the aim the game takes its throw back. Fire within 0.15 to 0.25 s of the aim is its gesture to
// brace and puts the grenade away, so an opening hand waits that out.
#pragma once

#include <optional>
#include <string_view>
#include <utility>

#include "core/grenade_pin.h"
#include "core/head_sample.h"
#include "core/pad_lease.h"
#include "core/throw_motion.h"
#include "xr/action_sync.h"

namespace xr {

class GrenadeGrip {
public:
    void Reset() { *this = {}; }
    // A grip that closed on the empty hand, just before the game gave it this grenade, holds the grenade.
    void Regrip() { open_ = true; }
    // Whether a throw the player made is still on its way. It goes on without the hand.
    bool Throwing() const { return throw_.has_value(); }
    // The triggers of one frame whose reply has the grenade. The grip and the trigger must each have been seen open before
    // they count, so one held from before the grenade was chosen does nothing.
    void Apply(std::string_view arms, const HandInput& right, bool ready, bool immersive, core::PadSample& pad);
    // The same for a frame whose reply says nothing of the grenade: a late one, or one for a hand out of the cameras.
    void Continue(core::PadSample& pad);
    // Whether the hand may go on with its gesture: the cameras see it, or lost it a moment ago while the controller still
    // says that the grip is pressed, as behind the head in the back swing of a throw.
    bool Follow(std::uint64_t now, bool answers, bool tracked);
    // The triggers of a frame whose reply has no grenade because the hand is out of sight. The grip keeps the arc, and a pull
    // waits for the hand to come back.
    void Pause(const HandInput& right, bool immersive, core::PadSample& pad);
    // The velocity of the opening hand, for as long as the game may still ask for it. A turn or a button is not steady: it
    // starts the stroke over in the same grip, and so does a hand out of sight. One that opens there throws with the stroke
    // it was last seen in, if that has only just ended. The eyes say how the body moved, and which way the player looked.
    std::optional<core::Swing> Track(std::uint64_t now, std::uint64_t located, const std::optional<core::Pose>& hand,
                                     const core::HeadSample& eyes, bool ready, bool steady, float grip,
                                     const std::optional<core::GrenadePin::Hand>& left = {});
    bool HoldsPin() const { return pin_.holding(); }
    bool TakePinClick() { return std::exchange(pin_click_, false); }

private:
    struct Reply { bool aimed = false, throwing = false; };
    struct Throw {
        std::uint64_t asked, stepped;           // the pull or the opening, and the last frame that carried it
        std::uint64_t heard;                    // the last reply with the grenade
        bool swung = false;                     // by the opening hand, and not by a pull of the trigger
        std::uint64_t seen = 0;                 // the last reply that had the game throwing
        std::optional<std::uint64_t> pressed;   // since when fire is down
        std::optional<std::uint64_t> taken;     // since when the game is on it, and fire up again
    };
    void ForgetHand();
    bool Waits(std::uint64_t now) const;  // for a hand out of sight whose grip is still pressed, or has only just thrown
    void Unseen(std::uint64_t now, const core::HeadSample& eyes, float grip);
    void Release(core::Swing swing, const core::HeadSample& eyes);
    bool Aiming(bool ready, const HandInput& right);
    // Follows the player's trigger. True in the frames that may begin a throw.
    bool Pulled(std::uint64_t now, std::uint8_t trigger);
    void Step(std::uint64_t now, std::optional<Reply> reply, core::PadKeys& keys);
    // Whether the immersive hand holds the grenade, or has let go of it so lately that the reply may not say so yet.
    bool Holds(std::uint64_t now) const { return held_ || (release_ && release_->Fresh(now)); }
    void Aimed(std::uint64_t now, std::uint8_t left);

    core::ThrowMotion motion_;
    core::GrenadePin pin_;
    bool needs_pin_ = false, pin_click_ = false;
    struct Sample { std::uint64_t game, pose; };
    std::optional<Sample> sample_;
    std::optional<std::uint64_t> seen_;  // when the cameras last had the hand
    struct Held { core::ThrowMotion before; Sample at; core::Pose hand; std::optional<core::Vec3> head; };
    std::optional<Held> last_;           // the last sample of the closed hand, to open it there
    std::optional<core::Swing> release_;
    std::optional<Throw> throw_;
    std::optional<std::uint64_t> aim_;      // since when the pad has aimed without a break, and its last frame
    std::uint64_t aim_seen_ = 0;
    std::optional<std::uint64_t> down_;     // since when the player holds the trigger
    bool trigger_open_ = false, spent_ = false;  // one pull is one throw, however long it stays down
    bool open_ = false, held_ = false;
};

}  // namespace xr
