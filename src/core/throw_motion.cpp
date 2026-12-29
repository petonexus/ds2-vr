#include "core/throw_motion.h"

#include <algorithm>
#include <tuple>

namespace core {
namespace {

std::optional<Vec3> Turn(Quat from, Quat to) {
    const auto q = Multiply(to, Conjugate(from));
    const Vec3 axis{q.x, q.y, q.z};
    const float sine = Length(axis);
    if (!(std::abs(sine * sine + q.w * q.w - 1.f) < .02f)) return {};
    if (sine < .0001f) return Vec3{};
    const float radians = 2 * std::atan2(sine, std::abs(q.w));
    return axis * (std::copysign(radians, q.w) / sine);
}

Vec3 Spin(Quat start, Quat middle, Quat release, std::uint64_t duration) {
    const auto first = Turn(start, middle), last = Turn(middle, release);
    // Both halves must turn consistently. A reseated or snapped controller cannot add spin from one sample.
    if (!first || !last || !(Dot(*first, *last) > 0)) return {};
    const auto whole = Turn(start, release);
    if (!whole || Dot(*whole, *first + *last) <= 0) return {};  // ambiguous after crossing a half turn
    const auto spin = *whole * (1000.f / duration);
    return Length(spin) <= Swing::kMaxSpin ? spin : Vec3{};
}

}  // namespace

// Real fingers let go 30 to 80 ms after the hand's fastest point, and by then the arm brakes and pulls the hand round to the
// other side. So the opening only says when. The piece takes the speed of the fastest stretch of the window that ends there,
// and the way the hand had on it.
std::optional<Vec3> ThrowMotion::Late(std::uint64_t tick, Vec3 at, std::optional<Vec3> head) const {
    constexpr std::uint64_t kHeldMs = 20;  // two poses at 72 to 120 Hz, over which 3 mm of noise is under a third of a metre a second
    constexpr float kDeliberate = 1.5f, kPath = .06f, kGoingOut = 1 / 3.f, kFastest = .9f;
    const auto place = [&](std::size_t i) { return i < count_ ? points_[i].hand.position : at; };
    const auto when = [&](std::size_t i) { return i < count_ ? points_[i].tick : tick; };
    const auto whole = at - place(0);
    const float path = Length(whole);
    if (path < kPath) return {};
    const auto out = whole * (1 / path);
    std::array<Vec3, std::tuple_size_v<decltype(points_)>> arm;  // each velocity that was the arm's own
    std::size_t arms = 0;
    float peak = 0, longest = 0;
    Vec3 last{};
    std::size_t from = 0;
    for (std::size_t i = 1; i <= count_; ++i) {
        longest = std::max(longest, Dot(place(i) - place(i - 1), out));
        while (from + 1 < i && when(i) - when(from + 1) >= kHeldMs) ++from;
        if (when(i) - when(from) < kHeldMs) continue;
        const float rate = 1000.f / (when(i) - when(from));
        last = (place(i) - place(from)) * rate;
        // A body that gets up or walks takes the hand along. That is not the arm's throw.
        const auto& moved = i < count_ ? points_[i].head : head;
        const auto body = moved && points_[from].head ? (*moved - *points_[from].head) * rate : Vec3{};
        if (Dot(last - body, last) < kDeliberate * Length(last)) continue;
        arm[arms++] = last;
        peak = std::max(peak, Length(last));
    }
    // One jump of the tracking is most of the way by itself.
    if (peak < kDeliberate || peak > Swing::kMostSpeed || longest > .6f * path) return {};
    // Halfway through its slowing a smooth throw still has more than a third of its speed. A hand that stopped, turned back
    // or sets the piece down has less. An overarm throw may already be on its way down, but as fast as a throw.
    const float going = Dot(last, out);
    if (going < kGoingOut * peak && !(going > 0 && Length(last) >= kDeliberate)) return {};
    // The end of the wind-up may still be in the window, and faster. An arm that throws goes round by as much as 130 degrees
    // until the fingers are open, but not straight back.
    const auto along = [&](const Vec3& v) { return Dot(v, last) > -.8f * Length(v) * Length(last); };
    peak = 0;
    for (std::size_t i = 0; i < arms; ++i)
        if (along(arm[i])) peak = std::max(peak, Length(arm[i]));
    Vec3 fastest{};
    for (std::size_t i = 0; i < arms; ++i)
        if (along(arm[i]) && Length(arm[i]) >= kFastest * peak) fastest = fastest + arm[i];
    const float length = Length(fastest);
    // Lowered, not thrown. But nobody lowers a piece at the speed of a blow: at somebody close by an overarm throw goes down as steeply.
    // In four recordings no closed hand with a piece went faster than 2.8 m/s without a swing.
    constexpr float kBlow = 4.5f;
    if (length < .001f || (fastest.y < -.5f * length && peak < kBlow)) return {};
    return fastest * (peak / length);
}

// An arm that throws hard is through before the grip reads open. In ten recorded throws the hand was fastest 45 to 112 ms
// earlier, and at the opening it was going down, across the body or already back. A real grenade leaves at the fastest
// point, so the throw is the way and the speed of the fastest stretch of the last 150 ms.
std::optional<Vec3> ThrowMotion::Thrown(std::uint64_t tick, Vec3 at, std::optional<Vec3> head) const {
    constexpr std::uint64_t kStrokeMs = 150, kHeldMs = 20;  // shorter stretches say more of the clock than of the hand
    constexpr float kDeliberate = 1.5f, kNearPeak = .9f, kOneStep = .5f;
    // The ten throws reached 5.7 to 6.6 m/s, and no other opening of that hand with a grenade came from 1.5. A hand that
    // fast has thrown, even if it has almost stopped: one of the ten was down to 1.48. A slower one may put the grenade away.
    constexpr float kHard = 4.5f, kAlmostStill = .75f;
    const auto place = [&](std::size_t i) { return i < count_ ? points_[i].hand.position : at; };
    const auto when = [&](std::size_t i) { return i < count_ ? points_[i].tick : tick; };
    std::array<Vec3, std::tuple_size_v<decltype(points_)>> strokes{};
    std::size_t count = 0;
    float peak = 0;
    Vec3 last{};
    for (std::size_t i = 1; i <= count_; ++i) {
        auto from = i - 1;
        while (from && when(i) - when(from) < kHeldMs) --from;
        if (tick - when(i) > kStrokeMs || when(i) - when(from) < kHeldMs) continue;
        const float rate = 1000.f / (when(i) - when(from));
        last = (place(i) - place(from)) * rate;
        // A body that gets up or walks takes the hand along. That is not the arm's throw.
        const auto& moved = i < count_ ? points_[i].head : head;
        const auto body = moved && points_[from].head ? (*moved - *points_[from].head) * rate : Vec3{};
        const float speed = Length(last);
        if (!(speed > 0) || Dot(last - body, last) < kDeliberate * speed) continue;
        strokes[count++] = last;
        peak = std::max(peak, speed);
    }
    if (!count || peak > 12 || Length(last) < (peak >= kHard ? kAlmostStill : kDeliberate)) return {};
    Vec3 way{};
    for (std::size_t i = 0; i < count; ++i)
        if (Length(strokes[i]) >= kNearPeak * peak) way = way + strokes[i];
    const float length = Length(way);
    if (!(length > 0) || way.y < -.5f * length) return {};  // lowered, not thrown
    const auto out = way * (1 / length);
    // One jump of the tracking is more than half of the way by itself, whether it stays or comes back. The longest step of
    // the ten throws, at 30 poses a second, was .44 of it.
    std::size_t first = 1;
    while (tick - when(first) > kStrokeMs) ++first;
    float least = Dot(place(first - 1), out), path = 0, longest = 0;
    for (std::size_t i = first; i <= count_; ++i) {
        const float along = Dot(place(i), out);
        longest = std::max(longest, along - Dot(place(i - 1), out));
        path = std::max(path, along - least);
        least = std::min(least, along);
    }
    if (longest > kOneStep * path) return {};
    return out * std::min(peak, 6.f);
}

bool ThrowMotion::Closed(float pressure) {
    open_ = pressure <= (open_ ? .7f : .4f);
    return !open_;
}

void ThrowMotion::Sample(std::uint64_t now, const std::optional<Pose>& hand, bool closed,
                         std::optional<std::uint64_t> located_ms, std::optional<Vec3> head, Velocity source) {
    if (!hand || !std::isfinite(Length(hand->position))) {
        *this = {};
        return;
    }
    const auto tick = located_ms.value_or(now);
    if (previous_ && (now < previous_->game || now - previous_->game > 75 ||
                      tick <= previous_->pose || tick - previous_->pose > 75)) *this = {};
    previous_ = Time{now, tick};
    if (closed) release_.reset();
    const bool cargo = source == Velocity::AtOpening;
    if (count_) {
        const auto& last = points_[count_ - 1];
        // A gap or a tracking jump breaks the gesture, including a snap turn.
        if (Length(hand->position - last.hand.position) > .012f * (tick - last.tick) + .025f) count_ = 0;
    }
    // The stroke of a grenade, and at 30 poses a second the one before it. The opening of a cargo throw can be found a whole
    // pose late.
    const std::uint64_t kept = cargo ? 120 : 190;
    while (count_ && (tick - points_[0].tick > kept || count_ == (cargo ? 16 : points_.size()))) {
        std::move(points_.begin() + 1, points_.begin() + count_, points_.begin());
        --count_;
    }
    if (closed) {
        points_[count_++] = {tick, *hand, head};
        return;
    }
    const auto count = count_;
    const auto velocity = !count ? std::nullopt : cargo ? Late(tick, hand->position, head) : Thrown(tick, hand->position, head);
    count_ = 0;
    std::size_t start = 0;
    while (start < count && tick - points_[start].tick > (cargo ? kept : 100)) ++start;
    if (!velocity || count - start < 2 || tick - points_[start].tick < 40) return;
    const auto& first = points_[start];
    const auto& mid = points_[start + (count - start) / 2];
    release_ = Swing{now, *velocity, Spin(first.hand.orientation, mid.hand.orientation, hand->orientation, tick - first.tick)};
}

std::optional<Vec3> ThrowMotion::Release(std::uint64_t now) const {
    if (!release_ || !release_->Fresh(now)) return {};
    return release_->velocity;
}

std::optional<Swing> ThrowMotion::Pending(std::uint64_t now) const {
    if (!release_ || !release_->Pending(now)) return {};
    return release_;
}

}  // namespace core
