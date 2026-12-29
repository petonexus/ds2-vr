#include "core/punch_motion.h"

#include <cmath>

namespace core {

namespace {

constexpr std::uint64_t kWindowMs = 200;  // the whole stroke, from the guard to the end of the reach
constexpr std::uint64_t kPulseMs = 90, kAgainMs = 500;  // how long a punch counts, and when the same hand may strike again
constexpr std::uint64_t kSlowMs = 380;  // from the hip to the end of the reach, at 2.5 m/s
constexpr float kClosed = 0.6f;           // grip, from the middle, ring and little finger

using Stroke = PunchMotion::Stroke;
constexpr Stroke kWhole{.travel = .26f, .world = .20f, .other = .15f, .lowest = -.58f, .speed = .0014f, .advances = 3};
// The first 10 cm of a stroke as fast as a whole one. A hand that swings beside the hip while walking begins lower.
constexpr Stroke kBegun{.travel = .10f, .world = .07f, .other = .055f, .lowest = -.48f, .speed = .0014f, .advances = 2};

// A stroke at an enemy beside the fist, any way but down. Two steps between samples are enough for a long one: the headset
// may give only thirty poses a second.
constexpr struct {
    float gap = 1.0f;      // a fist on guard, the rest of the arm, the game's sphere and half a body
    float touch = .50f;    // the sphere and half a body: from here every way out is a blow at him
    float travel = .12f, in_two_steps = .16f, speed = .0016f;  // metres, metres, metres per millisecond
    float highest = -.02f, away = .60f, behind = -.25f;  // where it may begin, from the eyes
    float shoulder = -.25f;  // above this a hand behind the eyes is at a strap or the backpack, not on guard
    float hip = -.40f;       // below this a hand that goes back only swings, or reaches for a holster
    float strap = .42f;      // nearer to the head than this, up there, are the things he carries
    float face = .25f;       // a hand that ends nearer to the eyes than this, seen from above, goes to the ear or the mouth
} kSwing;

// A blow thrown with the whole arm: too fast for a hand that reaches for something or swings with the steps. In the headset
// session S006 his hooks began beside the hip, 0.57 and 0.60 below the eyes, at 5 metres a second. In 38 minutes no
// closed hand went faster than 4 but to hit, and his running arms reached 3.4. So it may begin lower, and come from the side.
// In S017 an uppercut began 0.69 below.
constexpr struct {
    float travel = .25f, speed = .0040f;  // metres, metres per millisecond
    float lowest = -.74f;
    float back = -.3f;  // how far it may go back, of its way: a fist that is drawn home goes back
    float whole = .30f, ahead = .5f;  // with nobody known to be near: metres, and how much of its way goes ahead
} kHard;

// A blow at somebody's belly or hip goes down from the chest, and one from below begins beside the hip. What tells it from a
// hand that is put down, or that goes to the holster, is the enemy: the fist comes nearer to him on the way, and is quick.
constexpr struct {
    float out = .08f;      // where one that goes down begins, ahead of the eyes: a hand at a strap is beside them
    float gap = .65f;      // so near to him, seen from above
    float travel = .16f, speed = .0022f;  // metres, metres per millisecond
    float nearer = .25f;   // how much of its way brings it nearer to him, seen from above
    float down = -.93f;    // the steepest way
    float lowest = -.66f;
} kLow;

// The arm behind it in a run: back by at least half as much, and down to the belt. In the headset session S026 the
// other fist of 22 punches ended 0.28 to 0.40 below the eyes, and where it went back so far, at 0.31 and 0.33.
constexpr float kPumped = .5f, kPumpedTo = -.37f;

// An arm stretched out in front of the chest or the face is none that runs. In the headset session S017 no closed hand
// without a gun was so far ahead and so high while he walked or ran, but to hit.
constexpr float kStretched = .54f, kStretchedAt = -.34f;

float Level(const Vec3& v) { return std::hypot(v.x, v.z); }
Vec3 AsSeen(const Vec3& v, const Vec3& forward) { return {Dot(v, Cross(forward, {0, 1, 0})), v.y, Dot(v, forward)}; }

// Both fists before the mouth or the face, one near the other: he shields himself so, and strikes from there.
constexpr struct { float out = .08f, highest = .06f, across = -.15f; } kShield;

// In front of the chest, on either side, between the belt and the shoulder: where a stroke begins. Or behind the shield.
bool InGuard(const Vec3& d, const Vec3& forward, std::size_t side) {
    const float out = Dot(d, forward);
    const float across = Dot(d, Cross(forward, {0, 1, 0})) * (side ? 1.0f : -1.0f);
    const bool shield = out >= kShield.out;
    return out >= -0.12f && out <= 0.34f && across >= (shield ? kShield.across : -0.08f) && across <= 0.45f && d.y >= -0.58f &&
           d.y <= (shield ? kShield.highest : -0.02f);
}

float Highest(float out) { return out >= kShield.out ? kShield.highest : kSwing.highest; }

// Where a stroke in any direction may begin: not beside the hip, over the shoulder or behind the back. Eyes that look over
// the other shoulder leave a fist on guard a little behind them, by `turned`.
bool OnGuard(const PunchMotion::Trail::Point& point, float lowest, float turned = 0) {
    const auto& d = point.from_head;
    const float out = Dot(d, point.forward);
    return d.y >= lowest && d.y <= Highest(out) && out >= kSwing.behind && (out >= -turned || d.y <= kSwing.shoulder);
}

}  // namespace

void PunchMotion::Trail::Push(const Point& point) {
    if (count == kSamples) {
        for (std::size_t i = 1; i < kSamples; ++i) points[i - 1] = points[i];
        --count;
    }
    points[count++] = point;
}

void PunchMotion::Cancel() {
    for (auto& trail : trails_) trail.count = 0;
    pressed_until_ = 0;
}

bool PunchMotion::Leaving(std::uint64_t now) const {
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& trail = trails_[side];
        if (!trail.count || trail.points[trail.count - 1].time != now || !trail.points[trail.count - 1].closed) continue;
        const auto& end = trail.points[trail.count - 1];
        for (std::size_t k = trail.count - 1; k-- > 0;) {
            const auto& start = trail.points[k];
            if (!start.closed || now - start.time > 100 || start.time < quiet_until_) break;
            if (start.from_head.y < kBegun.lowest) continue;
            const auto far = [&](float out) { return out >= .03f && out >= .0009f * static_cast<float>(now - start.time); };
            if (far(Dot(end.from_head - start.from_head, end.forward)) && InGuard(start.from_head, start.forward, side)) return true;
            if (end.gap && *end.gap <= kSwing.gap && start.from_head.y <= Highest(Dot(start.from_head, start.forward)) &&
                far(Length(end.from_head - start.from_head)) &&
                Level(end.from_head) >= Level(start.from_head)) return true;
        }
    }
    return false;
}

// Before an enemy the first of a stroke is enough. While he walks or runs, one that was refused for the other hand may still be
// a whole one, as anywhere else: his arms are both under way. It may then begin as low as the hip, where the swing leaves the
// fist, if it is quick. A hand of one who stands there may be at a holster.
bool PunchMotion::Struck(std::size_t side, std::uint64_t now, bool enemy_near) const {
    if (!enemy_near) return Struck(side, now, kWhole);
    auto whole = kWhole;
    whole.speed = kLow.speed;
    return Struck(side, now, kBegun) || (walks_ && Struck(side, now, whole));
}

bool PunchMotion::Struck(std::size_t side, std::uint64_t now, const Stroke& least) const {
    const auto& trail = trails_[side];
    if (trail.count < 4 || !trail.points[trail.count - 1].closed) return false;
    const auto& end = trail.points[trail.count - 1];
    // Walk back while the hand stays closed, moves on, and does not jump: the oldest point is where the stroke began.
    std::size_t first = trail.count - 1;
    for (std::size_t k = trail.count - 1; k-- > 0;) {
        const auto& a = trail.points[k];
        const auto& b = trail.points[k + 1];
        if (!a.closed || now - a.time > kWindowMs || a.time < quiet_until_) break;
        if (Length(b.world - a.world) > 0.010f * static_cast<float>(b.time - a.time) + 0.020f) break;
        if (Dot(b.from_head - a.from_head, end.forward) < -0.02f) break;  // it drew back: a new stroke begins here
        first = k;
    }
    // From the back of the swing the way up to the chest is steep. Of one who runs or walks a stretched arm is a blow all the same.
    const bool out = walks_ && Stretched(side);
    for (std::size_t k = first; k + 3 < trail.count; ++k) {
        const auto& start = trail.points[k];
        const auto elapsed = now - start.time;
        if (start.time < quiet_until_ || Dot(start.forward, end.forward) < 0.85f || elapsed < 40 || start.from_head.y < least.lowest ||
            !InGuard(start.from_head, start.forward, side)) continue;
        const auto reach = end.from_head - start.from_head;
        const float distance = Dot(reach, end.forward);
        const float world = Dot(end.world - start.world, end.forward);
        const float lateral = Length(reach - end.forward * distance);
        const float travel = std::hypot(reach.x, reach.z);
        const float way = Length(reach);
        const bool hard = way >= kHard.whole && way >= kHard.speed * static_cast<float>(elapsed) && distance >= kHard.ahead * way;
        if (travel < least.travel || world < least.world || (!hard && !(out && lateral <= distance) && (lateral > 0.22f || lateral > 0.7f * distance)) ||
            Length(end.head - start.head) > 0.20f || distance < least.speed * static_cast<float>(elapsed)) continue;
        unsigned advances = 0;
        for (std::size_t i = k; i + 1 < trail.count; ++i)
            if (Dot(trail.points[i + 1].from_head - trail.points[i].from_head, end.forward) > 0.005f) ++advances;
        if (advances < least.advances) continue;
        if (!Stretched(side) && Pumps(side, start.time)) return false;
        return !OtherAlong(side, start.time, end.forward, least.other);
    }
    return false;
}

// The other hand going out with it pushes or reaches for something. It does not punch.
bool PunchMotion::OtherAlong(std::size_t side, std::uint64_t since, const Vec3& way, float most) const {
    const auto& other = trails_[1 - side];
    for (std::size_t i = 0; i < other.count; ++i)
        if (other.points[i].time >= since)
            return Dot(other.points[other.count - 1].from_head - other.points[i].from_head, way) > most;
    return false;
}

// Arms that swing with the steps. The other fist of a punch comes back to the chest, and that of a run goes to the belt.
bool PunchMotion::Pumps(std::size_t side, std::uint64_t since) const {
    if (!walks_) return false;
    const auto moved = [&](const Trail& trail) {
        const auto& end = trail.points[trail.count - 1];
        for (std::size_t i = 0; i < trail.count; ++i)
            if (trail.points[i].time >= since) return Dot(end.from_head - trail.points[i].from_head, end.forward);
        return 0.f;
    };
    const auto& other = trails_[1 - side];
    return other.count && other.points[other.count - 1].from_head.y <= kPumpedTo && -moved(other) >= kPumped * moved(trails_[side]);
}

bool PunchMotion::Stretched(std::size_t side) const {
    const auto& trail = trails_[side];
    if (!trail.count) return false;
    const auto& end = trail.points[trail.count - 1];
    return end.from_head.y >= kStretchedAt && Dot(end.from_head, end.forward) >= kStretched;
}

bool PunchMotion::Swung(std::size_t side, std::uint64_t now) const {
    const auto& trail = trails_[side];
    if (trail.count < 3) return false;
    const auto& end = trail.points[trail.count - 1];
    if (!end.closed || !end.gap || !(*end.gap <= kSwing.gap)) return false;
    float path = 0;
    for (std::size_t k = trail.count - 1; k-- > 0;) {
        const auto& start = trail.points[k];
        const auto& next = trail.points[k + 1];
        const auto elapsed = now - start.time;
        if (!start.closed || elapsed > kWindowMs || start.time < quiet_until_) break;
        path += Length(next.from_head - start.from_head);
        const std::size_t steps = trail.count - 1 - k;
        const auto& from = start.from_head;
        const auto reach = end.from_head - from;
        const bool hard = Length(reach) >= kHard.travel && Length(reach) >= kHard.speed * static_cast<float>(elapsed);
        const bool at_him = Length(reach) >= kLow.travel && Length(reach) >= kLow.speed * static_cast<float>(elapsed) && start.gap &&
                            *start.gap - *end.gap >= kLow.nearer * Length(reach) && *end.gap <= kLow.gap;
        const float lowest = hard ? kHard.lowest : at_him ? kLow.lowest : kBegun.lowest;
        if (steps < 2 || elapsed < 40 || !OnGuard(start, lowest) || Level(from) > kSwing.away) continue;
        if (Dot(start.forward, end.forward) < .85f || Length(end.head - start.head) > .20f) continue;
        const float travel = Length(reach), least = steps > 2 ? kSwing.travel : kSwing.in_two_steps;
        // In the room and as the head sees it: neither a step nor a turn of the whole body is a stroke.
        if (travel < least || travel < kSwing.speed * static_cast<float>(elapsed) || Length(end.world - start.world) < .7f * least ||
            Length(AsSeen(end.from_head, end.forward) - AsSeen(from, start.forward)) < .7f * least) continue;
        const auto way = reach * (1 / travel);
        const bool down = way.y < -.5f;
        if (down && (!at_him || way.y < kLow.down || Dot(from, start.forward) < kLow.out)) continue;
        if (path > 1.35f * travel || (Dot(way, end.forward) < -.3f && from.y < kSwing.hip)) continue;
        // Away from the body, or past it to the other side, and not to the face. A fist that comes home is as fast.
        const bool across = from.x * end.from_head.x + from.z * end.from_head.z < 0 || (hard && Dot(way, end.forward) > kHard.back);
        if ((!across && Level(end.from_head) < Level(from) - .1f * travel) || Level(end.from_head) < kSwing.face) continue;
        // Nor over the shoulder, to a strap or the backpack. An enemy behind him is farther out than those.
        if (Dot(end.from_head, end.forward) < 0 && end.from_head.y > kSwing.shoulder && Level(end.from_head) < kSwing.strap) continue;
        if (start.gap && *start.gap > kSwing.touch && *end.gap > *start.gap + .05f) continue;  // away from the enemy
        unsigned advances = 0;
        bool back = false;
        for (std::size_t i = k; i + 1 < trail.count; ++i) {
            const float step = Dot(trail.points[i + 1].from_head - trail.points[i].from_head, way);
            advances += step > .005f;
            back |= step < -.01f;
        }
        if (advances < 2 || back || OtherAlong(side, start.time, way, kBegun.other) || Pumps(side, start.time)) continue;
        // A hand that was already on its way there, from a holster or the backpack, does not begin a stroke in passing.
        bool passing = false;
        for (std::size_t i = k; i-- > 0 && !passing;) {
            const auto &a = trail.points[i], &b = trail.points[i + 1];
            if (Dot(b.from_head - a.from_head, way) < .0006f * static_cast<float>(b.time - a.time)) break;
            passing = !OnGuard(a, lowest, .10f) || (down && Dot(a.from_head, a.forward) < kLow.out);
        }
        if (!passing) return true;
    }
    return false;
}

bool PunchMotion::Press(std::uint64_t now, const Pose& eyes, const GripSample& hands, bool enemy_near, const Gaps& gaps, bool walks,
                        bool swings) {
    walks_ = walks;
    const auto cancel = [&] {
        Cancel();
        quiet_until_ = now + 80;  // a hand that was lost, or jumped, cannot begin a stroke at once
        return false;
    };
    if (last_ && now <= *last_) return cancel();
    if (last_ && now - *last_ > 70) cancel();
    last_ = now;
    if (!hands.grips[0] || !hands.grips[1] || !std::isfinite(Length(eyes.position))) return cancel();
    for (const auto& finger : hands.curls) {
        if (!(finger.index >= 0 && finger.index <= 1 && finger.grip >= 0 && finger.grip <= 1)) return cancel();
    }
    if (now < pressed_until_) return true;
    auto forward = Rotate(eyes.orientation, {0, 0, -1});
    forward.y = 0;
    const auto horizontal = Length(forward);
    if (!(horizontal >= 0.7f && horizontal <= 1.01f)) return cancel();
    forward = forward * (1.0f / horizontal);
    for (std::size_t side = 0; side < 2; ++side) {
        const auto at = hands.grips[side]->position;
        if (!std::isfinite(Length(at))) return cancel();
        auto& trail = trails_[side];
        const Trail::Point point{now, at, at - eyes.position, eyes.position, forward, hands.curls[side].grip >= kClosed, gaps[side]};
        // A jump between two samples starts the trail again, and the quiet time keeps it from counting.
        if (trail.count) {
            const auto& before = trail.points[trail.count - 1];
            if (Length(at - before.world) > 0.010f * static_cast<float>(now - before.time) + 0.020f) {
                trail.count = 0;
                quiet_until_ = now + 80;
            }
        }
        trail.Push(point);
    }
    if (held_ && now - held_->at >= kAgainMs) held_.reset();
    for (std::size_t side = 0; side < 2; ++side) {
        // After a stroke of the swing its own arm and the other one are as quiet as after a punch, or each turn of the arms would
        // be one. But it was a punch if the swing ends right then, or if the arm goes on until it is stretched out.
        const bool out = Stretched(side), own = held_ && held_->side == side;
        const bool after_all = own && ((!swings && now - held_->at < kPulseMs) || (out && now - held_->at <= kSlowMs));
        const bool quiet = held_ && !out && (own || now < held_->other_until);
        if (!after_all && (now < next_[side] || quiet || !(Struck(side, now, enemy_near) || Swung(side, now)))) continue;
        if (!after_all && swings && !out) {
            if (!held_) held_ = {now, side, now + (enemy_near || (gaps[side] && *gaps[side] <= kSwing.gap) ? 300 : kAgainMs)};
            continue;
        }
        held_.reset();
        Cancel();
        side_ = side;
        pressed_until_ = now + kPulseMs;
        next_[side] = now + kAgainMs;
        next_[1 - side] = now + (enemy_near || (gaps[side] && *gaps[side] <= kSwing.gap) ? 180 : kAgainMs);  // left and right in turn against an enemy
        return true;
    }
    return false;
}

}  // namespace core
