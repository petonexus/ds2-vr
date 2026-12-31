// A loose magazine has its own origin. Fit the glove carrying it to the mount measured before the old one fell.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/magazines.h"

namespace core {

struct MagazineReading {
    std::uint64_t cycle, tick;
    Pose mount, spare;  // both in the same player model frame
};

class MagazineFit {
public:
    // Only the arm solver's copy of the left grip. The controller, trigger and the reload never see this adjustment.
    void Draw(std::uint64_t now, const MagazineReading& seen, const Pose& room, const Pose& right, Pose& left,
              bool long_gun, bool physical = false) {
        if (cycle_ != seen.cycle || long_gun_ != long_gun || now < last_ || now - last_ > 100) *this = {};
        long_gun_ = long_gun;
        last_ = now;
        cycle_ = seen.cycle;
        part_ = 0;
        // The weapon can finish a tick while the pose is being sampled on the other thread.
        if (!cycle_ || (seen.tick > now ? seen.tick - now > 20 : now - seen.tick > 100)) { *this = {}; return; }
        const auto hand = Local(right, left);
        const auto end = MagazineMotion::Contact{{}, true}.DrawGrip(long_gun_, {});
        const auto off = hand.position - end.position;
        const float depth = MagazineMotion::Depth(long_gun_);
        // In right-grip axes +Z is down. The existing guide alone puts the palm square on this line.
        if (!(std::abs(hand.orientation.w) > .99999f && std::hypot(off.x, off.y) < .001f && off.z >= -.001f && off.z < depth)) {
            pending_.reset();
            return;
        }
        if (!target_) {
            // An aligned pause in the guide can calibrate a physical reload before the click.
            // Do not pair a moving palm with a reading from the previous weapon update.
            if (off.z > (physical ? depth * .80f : .001f)) { pending_.reset(); return; }
            // Keep the entire transform from the held piece to the palm. Never subtract the two joint origins.
            const auto palm = Local(seen.spare, Placed(room, left));
            const auto aim = Local(Placed(room, right), Placed(seen.mount, palm));
            const auto by = aim.position - end.position;
            // Reject a different joint, a reversed mesh or a stale animation. Require two independent, settled updates.
            if (!(std::abs(aim.orientation.w) > .965f && Length(by) <= .16f && by.z <= .005f && aim.position.z > 0)) {
                pending_.reset();
                return;
            }
            if (!pending_ || seen.tick < first_ || std::abs(off.z - pending_depth_) > .003f ||
                Length(aim.position - pending_->position) > .003f ||
                std::abs(Multiply(Conjugate(aim.orientation), pending_->orientation).w) < .9999f) {
                pending_ = aim;
                pending_depth_ = off.z;
                first_ = seen.tick;
                still_ = now;
                return;
            }
            // The engine can publish two old joint readings during one hand update. Both clocks must see the pause.
            if (seen.tick - first_ < 30 || now - still_ < 30) return;
            target_ = aim;
            start_ = now;
        }
        // Freeze the measurement for this pickup. Otherwise the correction would become its own input.
        part_ = std::clamp(1.f - off.z / depth, 0.f, 1.f) * std::min(1.f, float(now - start_) / 90.f);
        Apply(right, left, part_);
    }

    // The hand opens at the same physical pose. Let the empty glove come back to the controller over a few frames.
    void Open(std::uint64_t now, const Pose& right, Pose& left) {
        if (!target_ || now < last_ || now - last_ >= 90 || !part_) { *this = {}; return; }
        Apply(right, left, part_ * (1.f - float(now - last_) / 90.f));
    }

private:
    static Pose Local(const Pose& frame, const Pose& other) {
        const auto back = Conjugate(frame.orientation);
        return {Multiply(back, other.orientation), Rotate(back, other.position - frame.position)};
    }

    void Apply(const Pose& right, Pose& left, float part) const {
        const auto end = MagazineMotion::Contact{{}, true}.DrawGrip(long_gun_, {});
        left.position = left.position + Rotate(right.orientation, target_->position - end.position) * part;
        left.orientation = Multiply(left.orientation, Between({}, target_->orientation, part));
    }

    std::uint64_t cycle_ = 0, last_ = 0, first_ = 0, still_ = 0, start_ = 0;
    std::optional<Pose> pending_, target_;
    bool long_gun_ = true;
    float part_ = 0, pending_depth_ = 0;
};

}  // namespace core
