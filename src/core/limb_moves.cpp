#include "core/limb_moves.h"

#include <algorithm>
#include <cmath>

namespace core {
namespace {

constexpr float kStretch = .03f;               // metres that a bone may be longer in one of the two: an arm can be drawn longer to reach
constexpr float kApart = .7071f;               // cosine of half of the 90 degrees between the turns of two neighbours
constexpr float kElbow = .05f, kCuff = .04f;   // metres to both sides of the joint over which the skin changes from one part to the next
constexpr float kSleeve = .08f, kPalm = .12f;  // metres around the bones

Vec3 Seen(const WorldPlace& at, const WorldPlace& from) {
    return {static_cast<float>(at[0] - from[0]), static_cast<float>(at[1] - from[1]), static_cast<float>(at[2] - from[2])};
}
bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool Unit(Quat q) { return std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < 1e-2f; }

float Smooth(float part) {
    part = std::clamp(part, 0.f, 1.f);
    return part * part * (3 - 2 * part);
}
float FromLine(Vec3 a, Vec3 b, Vec3 point) {
    const auto way = b - a;
    const float along = std::clamp(Dot(point - a, way) / std::max(Dot(way, way), 1e-6f), 0.f, 1.f);
    return Length(point - a - way * along);
}

}  // namespace

std::optional<LimbMoves> Between(const LimbPose& known, const LimbPose& other, const WorldPlace& from) {
    if (known.epoch != other.epoch) return {};
    LimbMoves out;
    std::array<Vec3, 4> then{};
    for (std::size_t i = 0; i < then.size(); ++i) {
        out.joints[i] = Seen(known.joints[i], from), then[i] = Seen(other.joints[i], from);
        if (!Finite(out.joints[i]) || !Finite(then[i])) return {};
    }
    for (std::size_t i = 0; i < out.moves.size(); ++i) {
        if (!Unit(known.turns[i]) || !Unit(other.turns[i])) return {};
        if (!(std::abs(Length(out.joints[i + 1] - out.joints[i]) - Length(then[i + 1] - then[i])) <= kStretch)) return {};
        out.moves[i] = {Multiply(other.turns[i], Conjugate(known.turns[i])), out.joints[i], then[i] - out.joints[i]};
        if (i && !(std::abs(Multiply(out.moves[i].rotation, Conjugate(out.moves[i - 1].rotation)).w) >= kApart)) return {};
    }
    return out;
}

float OffLimb(const LimbMoves& limb, Vec3 point) {
    const auto& at = limb.joints;
    return std::min({FromLine(at[0], at[1], point) - kSleeve, FromLine(at[1], at[2], point) - kSleeve, FromLine(at[2], at[3], point) - kPalm});
}

std::array<float, 3> PartsAt(const LimbMoves& limb, Vec3 point) {
    const auto& at = limb.joints;
    // Past a joint, seen along the middle between the two bones that meet there, so that a bent arm has one border and not two.
    const auto past = [&](std::size_t joint) {
        const auto to = at[joint] - at[joint - 1], on = at[joint + 1] - at[joint];
        const auto way = to * (1 / std::max(Length(to), 1e-3f)) + on * (1 / std::max(Length(on), 1e-3f));
        return Dot(point - at[joint], way) / std::max(Length(way), 1e-3f);
    };
    const float forearm = Smooth(past(1) / (2 * kElbow) + .5f), hand = Smooth(past(2) / (2 * kCuff) + .5f);
    return {1 - forearm, forearm * (1 - hand), forearm * hand};
}

Vec3 WithLimb(const LimbMoves& limb, Vec3 point) {
    const auto parts = PartsAt(limb, point);
    Vec3 to;
    for (std::size_t i = 0; i < parts.size(); ++i) to = to + Apply(limb.moves[i], point) * parts[i];
    return to;
}

LimbPose Placed(const LimbPose& in_model, const BodyPlace& body) {
    LimbPose out;
    for (std::size_t i = 0; i < out.joints.size(); ++i) {
        const auto way = Rotate(body.turn, Seen(in_model.joints[i], {}));
        out.joints[i] = {body.at[0] + way.x, body.at[1] + way.y, body.at[2] + way.z};
    }
    for (std::size_t i = 0; i < out.turns.size(); ++i) out.turns[i] = Multiply(body.turn, in_model.turns[i]);
    out.epoch = in_model.epoch;
    return out;
}

void LimbTies::Seen(const WristGaps& gaps, float apart) {
    constexpr float kSkin = .035f, kMost = .15f;  // metres of glove and sleeve before the wrist, and what a gap beside the arm counts at most
    if (!(apart >= .03f)) return;
    for (const float gap : gaps) if (!std::isfinite(gap)) return;
    const auto best = Best();
    const float part = 1.f / static_cast<float>(std::min(++seen_, 48));
    for (std::size_t i = 0; i < gaps.size(); ++i) {
        const float off = std::min(std::abs(gaps[i] - kSkin), kMost);
        if (best == i) worst_ = std::max(worst_, off);
        off_[i] += (off - off_[i]) * part;
    }
}

std::optional<std::size_t> LimbTies::Best() const {
    constexpr float kFits = .03f;  // metres
    if (seen_ < kEnough) return {};
    const auto best = std::ranges::min_element(off_);
    if (!(*best <= kFits)) return {};
    return static_cast<std::size_t>(best - off_.begin());
}

void LimbBook::Posed(double seconds, LimbsPosed in_model, const BodyPlace& body, const std::array<unsigned, 2>& holds) {
    constexpr float kStride = .8f, kTurned = .9f;  // metres that he can go in one update, and the cosine of half of the 50 degrees that he can turn
    const std::lock_guard lock(lock_);
    const auto& before = poses_[(count_ + poses_.size() - 1) % poses_.size()];
    const bool stays = count_ && seconds - before.seconds <= kFresh && Length(core::Seen(body.at, before.body.at)) <= kStride &&
                       std::abs(Multiply(body.turn, Conjugate(before.body.turn)).w) >= kTurned;
    for (std::size_t side = 0; side < in_model.size(); ++side) {
        if (!in_model[side] || !stays || holds[side] != holds_[side]) ++epochs_[side];
        if (in_model[side]) in_model[side]->epoch = epochs_[side];
    }
    holds_ = holds;
    poses_[count_++ % poses_.size()] = {seconds, in_model, body};
}

void LimbBook::Numbered(std::uint32_t serial, double seconds) {
    if (!serial) return;
    const std::lock_guard lock(lock_);
    const bool even = count_ == last_ + 1;
    pages_[serial % pages_.size()] = {serial, seconds, count_, even};
    if (last_ && !even) ++uneven_;
    last_ = count_;
}

LimbsPosed LimbBook::Of(std::uint32_t serial, LimbTie tie) const {
    const std::lock_guard lock(lock_);
    const auto& page = pages_[serial % pages_.size()];
    if (!serial || page.serial != serial || !page.even || page.count <= tie.pose || tie.body > tie.pose || count_ - page.count + tie.pose >= poses_.size()) return {};
    const auto &pose = poses_[(page.count - 1 - tie.pose) % poses_.size()], &body = poses_[(page.count - 1 - tie.body) % poses_.size()];
    LimbsPosed out;
    if (page.seconds - pose.seconds > kFresh) return out;
    for (std::size_t side = 0; side < out.size(); ++side)
        if (pose.limbs[side] && body.limbs[side] && pose.limbs[side]->epoch == body.limbs[side]->epoch) out[side] = Placed(*pose.limbs[side], body.body);
    return out;
}

std::uint32_t LimbBook::uneven() const {
    const std::lock_guard lock(lock_);
    return uneven_;
}

}  // namespace core
