// When a hand asks the game for a piece of cargo, and when it lets the piece go.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "core/pose.h"

namespace core {

// One hand, on one thread at a time. Times are in milliseconds.
class HandGrab {
public:
    // Each sample of the controller: how far the grip and the trigger are squeezed, from 0 to 1. Each closes past most of
    // the way and opens only well below that, so a hand held halfway does not flicker. A sample after a gap, as when the
    // arms stopped for a menu or VR was off, starts the hand afresh: a grip closed by then is no reach, and a piece it holds
    // stays until a close and an open. Losing tracking cancels current requests. After it returns the hand must be
    // seen open before another close can start a reach or take control of a piece it already holds. Only a hand that was
    // closed on its piece, and is seen closed for a while after it came back, never let go: its next opening counts.
    void Feel(std::uint64_t now, float grip, float trigger, bool tracked = true) {
        Feel(now, grip, trigger, tracked, grip, trigger);
    }
    // The physical pressure decides contact and release. The eased fingers still help verify tracking recovery.
    void Feel(std::uint64_t now, float grip, float trigger, bool tracked, float grip_input, float trigger_input);
    // The grip closed a moment ago and no request has used that close yet.
    bool Reaching(std::uint64_t now) const;
    // An accepted pickup can outlast proximity and a second press. The game's hand still owns it.
    bool InFlight(std::uint64_t now) const;
    // An unsuccessful try can retry that ID until the squeeze expires. It cannot change targets.
    bool Select(std::uint64_t now, std::uint64_t id);
    bool selected() const { return selected_.has_value(); }
    // This close has found something else to do, such as a piece in the other hand or an edge, so it reaches for no piece.
    void Spend() { reached_at_.reset(); }
    bool closed() const { return physical_; }
    // Called on the native holding update, including while the player still has a closed grip.
    bool Controls(std::uint64_t id);
    // The game took a request for a piece on this close. Until the piece comes, or for a few seconds, the hand means to keep it.
    void Asked(std::uint64_t now, std::optional<std::uint64_t> id = {});
    // Consume an opening even if the native action refused it. A later action needs a new close.
    void FinishRelease() { Feel(0, 0, 0, false); }
    // Whether the game should put down what this hand holds: true on every sample until the hand is empty, so a request the
    // game missed is made again. Only a hand that was closed on its piece, or asked for it, lets it go. One that finds a
    // piece there already, as after the mod was swapped, waits for a close and an open.
    // When the sampled curl is eased, give the real controller values as well so that easing cannot count as an opening.
    // A verified throw may open before the visual curl follows the controller.
    bool LetsGo(std::uint64_t now, bool holding, float grip_input = 0, float trigger_input = 0, bool throw_open = false);

private:
    bool wait_open_ = false;
    bool grip_ = false, trigger_ = false, physical_ = false;
    std::optional<std::uint64_t> reached_at_;  // a close that no request has used
    std::optional<std::uint64_t> asked_at_;    // a piece on its way
    std::optional<std::uint64_t> selected_, owned_;  // requested and confirmed piece IDs
    bool releasing_ = false;
    bool kept_ = false;
    std::optional<std::uint64_t> felt_at_;
    bool held_before_ = false;               // closed on `before_` when the samples stopped
    std::optional<std::uint64_t> before_;
    std::optional<std::uint64_t> back_at_, back_last_;  // closed again since, and in the last sample
};

// Whether a hand that lets go reaches over its shoulder to the back: behind the shoulder, and not down at the hip.
// `forward` and `up` are the chest's. A cue can leave room for the hand to move while it opens.
bool BehindTheShoulder(Vec3 hand, Vec3 shoulder, Vec3 forward, Vec3 up, float margin = 0);

// The hand can grasp cargo at its own backpack shoulder, away from the opposite shoulder and either hip.
bool AtBackpackShoulder(Vec3 hand, Vec3 shoulder, Vec3 forward, Vec3 up);

inline constexpr float kFloorReach = 0.45f;

// Measured from a tracked palm in model space. The game's anchor can be at the bottom of a floor case.
bool CargoWithinReach(Vec3 palm, Vec3 piece);

// A piece's own box in the palm's space: its origin, its unit axes, and its two corners along them.
struct CargoBox {
    Vec3 at, right, forward, up;
    Vec3 low, high;
};
// Metres from a point to the box's surface, zero inside it.
float CargoGap(Vec3 point, const CargoBox& box);
// From the middle of the grip to a surface that the outside of the glove touches.
inline constexpr float kGloveTouch = 0.10f;

// The original tracker reach sorts before the rendered glove fallback, then by distance to the piece. With its box, a case that
// the palm or the glove touches from outside on any face sorts before one only within reach, by the distance to the surface.
std::optional<std::pair<bool, float>> RankCargoContact(Vec3 palm, Vec3 piece, std::optional<Vec3> glove,
                                                       const std::optional<CargoBox>& box = {});

}  // namespace core
