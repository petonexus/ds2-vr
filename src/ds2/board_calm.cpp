#include "ds2/board_calm.h"

#include <algorithm>
#include <cmath>

#include "core/hand_curl.h"
#include "core/stance.h"

namespace ds2 {

using core::Vec3;

RiderHold BoardCalm::Follow(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head, bool on_board,
                            float ms) noexcept {
    constexpr float kMost = 1.4f;                         // metres that the hips can be moved
    constexpr float kComesMs = 600;                       // to get there
    constexpr float kGoesMs = 120, kGone = .005f;         // the time in which the trunk comes to hang from the head on foot
    constexpr float kSquat = .28f;                        // from the ankles to the hips, as deep as the legs fold
    constexpr float kUpright = .35f, kKneesMs = 700;      // metres of the game's hips beside the board, and to follow his knees
    const float level = std::hypot(anchor.right.x, anchor.right.y), passed = std::max(ms, 0.f);
    stays_ = part_ == 0 ? (on_board ? 1.f : 0.f) : core::Eased(stays_, on_board ? 1.f : 0.f, passed, kGoesMs);
    if (!(stays_ > kGone) || !native.spine || !native.legs || !(level > .1f) || !OnShoulders(native, anchor, kRiderReach)) {
        part_ = 0;
        return {};
    }
    const auto& legs = *native.legs;
    const Vec3 ahead{-anchor.right.y / level, anchor.right.x / level, 0};
    const float follows = part_ == 0 ? 1.f : std::abs(legs.hips.x) < kUpright ? 1 - std::exp(-passed / kKneesMs) : 0.f;
    for (std::size_t side = 0; side < knees_.size(); ++side) {
        const auto way = KneeWay(legs.joints[side], ahead);
        const auto mixed = knees_[side] + (way - knees_[side]) * follows;
        knees_[side] = core::Length(mixed) > .1f ? mixed * (1 / core::Length(mixed)) : way;
    }
    if (on_board) part_ = std::min(1.f, part_ + passed / kComesMs);

    // The hips stand under the neck of a level head, and as far below the shoulders as the trunk is long. So it neither leans nor
    // pushes the collar up to a head that comes down in the room. Riding straight on, the shoulders hung this much lower than asked for
    // in S047 / 004. They keep that place in a bend.
    constexpr float kLower = .04f, kShortest = .35f;      // and the least height of a trunk that leans after the head, in its length
    const auto shoulders = anchor.eyes + anchor.right * head.position.x + anchor.back * (head.position.z + core::Stance::kEyeSetback);
    const auto under = anchor.eyes - ahead * kNeckBehindEyes;
    const float trunk = core::Length((native.joints[0].model + native.joints[3].model) * .5f - native.spine->front());
    const float aside = std::hypot(shoulders.x - under.x, shoulders.y - under.y);
    const float rise = std::sqrt(std::max(trunk * trunk - aside * aside, trunk * trunk * kShortest * kShortest));
    const float ankles = (legs.joints[0][2].z + legs.joints[1][2].z) * .5f;
    auto move = Vec3{under.x, under.y, std::max(RidersShoulders(anchor, head) - kLower - rise, ankles + kSquat)} - native.spine->front();
    if (const float far = core::Length(move); far > kMost) move = move * (kMost / far);
    return {move * (part_ * part_ * (3 - 2 * part_) * stays_), knees_, part_ * stays_};
}

}  // namespace ds2
