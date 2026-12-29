// Where a piece of cargo is besides one hand: between two hands, or against an upper arm, where it can stay (issue 133). And how far the fingers close round it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/hand_curl.h"
#include "core/hand_grab.h"
#include "core/pose.h"

namespace core {

// `held` is where the hand that has the piece would hold it alone, `first` the palm of that hand, `own` the point of the piece,
// in its own axes, that the other palm closed on, and `second` that palm now. The piece turns about the first palm until that
// point looks at the second one, and stands halfway where the hands are a little nearer or farther than it is wide. Nothing when
// they are not on it any more: a hand has gone away with its grip still closed.
std::optional<Pose> BetweenHands(const Pose& held, Vec3 first, Vec3 own, Vec3 second);
inline constexpr float kHandsPart = .15f;
// Where the second palm holds the piece by now, in its own axes. A hand that pulls along the piece slides on it, up to its end. On
// 23 December he closed the second hand 24, 28 and 38 cm from the first, drew the two 15 cm farther apart, and lost it each time.
// `alone` is the piece as the first hand would hold it by itself.
Vec3 SlidesTo(const CargoBox& alone, Vec3 first, Vec3 own, Vec3 second);
inline constexpr float kHandsGive = .05f;  // nearer or farther than this and it slides

// An upper arm carries small pieces on its outside. The thighs are left out: the game's slots at the
// waist refused each of the three pieces that were tried there.
enum class Limb : std::uint8_t { LeftArm, RightArm };
struct LimbNow {
    Vec3 from, to;  // the shoulder and the elbow
    Vec3 outward;   // away from the trunk, a unit
};
using Limbs = std::array<std::optional<LimbNow>, 2>;

// Against which upper arm this hand, 0 left and 1 right, holds the piece: only that of the other hand. The piece has to be outside,
// never before the chest. `was` is the limb of the sample before, which holds on a little farther.
std::optional<Limb> LimbUnder(const CargoBox& piece, const Limbs& limbs, int hand, std::optional<Limb> was);

// How near a hand has to close to a piece that he wears, from the palm or the glove that is drawn. On 23 December he closed a hand
// four times at a piece on his other upper arm, up to 20 cm from where a case of 12 x 26 x 26 cm would lie, and none of his 75 other
// closings on foot came nearer to that than 22 cm.
// At the hip a hand also closes for the holster, so there it has to touch the piece.
inline constexpr float kWornReach = .20f, kWaistReach = .06f;
std::optional<float> ReachesWorn(Vec3 palm, std::optional<Vec3> glove, const CargoBox& piece, bool on_arm);

// The hand has to rest there. One that swings past, or opens on the way down, leaves the piece to the ground as always.
class LimbRest {
public:
    static constexpr std::uint64_t kRestMs = 250;
    static constexpr float kStill = .35f;  // metres a second
    // One sample. The limb where the piece would stay if the hand opened now.
    std::optional<Limb> Feel(std::uint64_t now, std::optional<Limb> touched, Vec3 palm);
    std::optional<Limb> touched() const { return touched_; }
    void Reset() { *this = {}; }

private:
    std::optional<Limb> touched_;
    std::uint64_t since_ = 0, last_ = 0;
    Vec3 palm_;
};

// A hand as it is drawn: the middle of its palm, and unit axes along the fingers, towards the thumb and out of the palm.
struct PalmNow {
    Vec3 at, fingers, thumb, facing;
};
// How far each finger closes before it meets the box. One that is in it while it is straight goes on until it is out: round the edge
// that the hand holds. Where no curl brings it out, the hand itself is in the box, and it stays as open as it goes in least.
HandCurl CurlOnto(const PalmNow& hand, const CargoBox& box);
inline constexpr HandCurl kAroundHandle{.88f, .88f, .8f};

}  // namespace core
