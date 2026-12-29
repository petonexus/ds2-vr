// The bed of a truck and the rack of a motorcycle, for a hand that loads a box (issue 145) or takes one off (issue 156). Everything is
// in the vehicle's own axes: x to its right, y ahead, z up, in metres.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/cargo_list.h"
#include "core/pose.h"

namespace core {

struct BedBox {
    Vec3 low, high;
};

// Over the places at which boxes stand. None makes no bed, nor do places that lie too far apart to belong to one: then what was read
// is something else.
class BedPlaces {
public:
    static constexpr float kMost = 6;
    void Add(Vec3 at) {
        if (!std::isfinite(Length(at))) return;
        if (!box_) box_ = BedBox{at, at};
        auto &low = box_->low, &high = box_->high;
        low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
        high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
    }
    std::optional<BedBox> box() const {
        if (!box_) return {};
        const auto size = box_->high - box_->low;
        return size.x <= kMost && size.y <= kMost && size.z <= kMost ? box_ : std::nullopt;
    }

private:
    std::optional<BedBox> box_;
};

// How far around those places a hand is still at the bed. A box stands up from its place, and a hand holds it by its side. Ahead of
// the bed are the cab and its doors, or the saddle, so there it ends soon: a hand at the door gets in, as always.
inline constexpr float kBedBeside = .35f, kBedBehind = .35f, kBedAhead = .15f, kBedAbove = .9f, kBedBelow = .35f;
inline constexpr float kBedKeeps = .10f;  // a hand that was at it is so a little farther out, so that it does not flicker at the rim

inline bool AtBed(const BedBox& bed, Vec3 at, bool was) {
    const float more = was ? kBedKeeps : 0;
    return at.x >= bed.low.x - kBedBeside - more && at.x <= bed.high.x + kBedBeside + more && at.y >= bed.low.y - kBedBehind - more &&
           at.y <= bed.high.y + kBedAhead + more && at.z >= bed.low.z - kBedBelow - more && at.z <= bed.high.z + kBedAbove + more;
}

// How far a point is from the places themselves, to choose between two vehicles.
inline float FromBed(const BedBox& bed, Vec3 at) {
    const auto out = [](float low, float high, float v) { return std::max({low - v, 0.0f, v - high}); };
    return Length({out(bed.low.x, bed.high.x, at.x), out(bed.low.y, bed.high.y, at.y), out(bed.low.z, bed.high.z, at.z)});
}

// The box in one hand. It has to be at the bed for a moment, and the game has to have room for it. Then the hand feels it once, and
// opening it there loads the box. An upper arm can offer to keep the same box: what the hand felt last is what happens.
class BedLoad {
public:
    static constexpr std::uint64_t kDwellMs = 120;

    // One sample. `arm` is that an upper arm would keep it now. True while an opening would load it.
    bool Feel(std::uint64_t now, bool at, bool fits, bool arm) {
        const bool arm_began = arm && !arm_;
        arm_ = arm;
        if (!at || !fits) {
            since_.reset();
            loads_ = passed_ = false;
            return false;
        }
        if (!since_) since_ = now;
        if (!arm) passed_ = false;
        if (loads_ && arm_began) loads_ = false, passed_ = true;  // the arm was felt after the bed
        if (!loads_ && !passed_ && now - *since_ >= kDwellMs) loads_ = pulse_ = true;
        return loads_;
    }
    bool loads() const { return loads_; }
    bool TakePulse() {
        const bool pulse = pulse_;
        pulse_ = false;
        return pulse;
    }
    void Reset() { *this = {}; }

private:
    std::optional<std::uint64_t> since_;
    bool loads_ = false, passed_ = false, arm_ = false, pulse_ = false;
};

// An empty hand at the bed. One that came empty and rests there asks for the vehicle's load. One that has just put a box down there
// does not, until it has been away.
class BedReach {
public:
    static constexpr std::uint64_t kRestMs = 300, kSpanMs = 60;
    static constexpr float kSpeed = .35f;  // metres a second, as for the hand behind his back
    static constexpr float kAway = .30f;   // from where it put a box down, before a grip there means the vehicle again

    // One sample with a palm in the vehicle's axes, or none without a hand or a bed.
    void Feel(std::uint64_t now, std::optional<Vec3> palm, const BedBox& bed, bool empty) {
        if (!palm) {
            *this = {};
            return;
        }
        at_ = AtBed(bed, *palm, at_);
        if (from_ && !at_ && Length(*palm - *from_) > kAway) from_.reset();
        if (!empty) came_empty_ = false;
        else if (!at_) came_empty_ = true;
        if (!mark_at_ || now < *mark_at_) mark_ = *palm, mark_at_ = now, slow_ = false;
        else if (now - *mark_at_ >= kSpanMs) {
            slow_ = Length(*palm - mark_) < kSpeed * static_cast<float>(now - *mark_at_) / 1000;
            mark_ = *palm;
            mark_at_ = now;
        }
        if (!at_ || !empty || !came_empty_ || !slow_) rests_.reset();
        else if (!rests_) rests_ = now;
        rested_ = rests_ && now - *rests_ >= kRestMs;
    }
    // It has just let a box go onto the bed. From here its grip is nobody's until it has left.
    void Loaded(Vec3 palm) { from_ = palm, came_empty_ = false, rests_.reset(), rested_ = false; }
    bool at() const { return at_; }
    bool rested() const { return rested_; }
    // Whether a grip here must not get him into the vehicle.
    bool keeps() const { return at_ || from_; }

private:
    std::optional<std::uint64_t> rests_, mark_at_;
    std::optional<Vec3> from_;
    Vec3 mark_{};
    bool at_ = false, came_empty_ = false, slow_ = false, rested_ = false;
};

// The list of the vehicle's load (issue 156), opened by that hand and closed when it leaves. The grip takes the lit piece, once for each
// closing, as in the list behind his back.
class BedListHand {
public:
    static constexpr std::uint64_t kLeavesMs = 250;  // away from the bed for this long, so a glance of the tracking does not close it

    using Step = CargoListHand::Step;
    // Once per frame. `rested` and `at` are of the hand at the bed, `allowed` that nothing else has the hands or the view.
    Step Follow(std::uint64_t now, bool rested, bool at, float grip, float index, bool allowed) {
        if (at) at_ = now;
        if (!open_) {
            if (!allowed || !rested || !(grip <= CargoListHand::kOpen && index <= CargoListHand::kOpen)) return Step::None;
            open_ = opened_ = true;
            return Step::Opens;
        }
        if (!allowed || now < at_ || now - at_ > kLeavesMs) {
            open_ = false;
            return Step::Closes;
        }
        if (grip <= CargoListHand::kOpen) opened_ = true;
        else if (grip >= CargoListHand::kClosed && opened_) {
            opened_ = false;
            return Step::Takes;
        }
        return Step::None;
    }
    void Took() { open_ = false; }
    bool open() const { return open_; }

private:
    std::uint64_t at_ = 0;
    bool open_ = false, opened_ = false;
};

}  // namespace core
