#include "core/arm_run.h"

#include <algorithm>
#include <cmath>

namespace core {
namespace {

// Metres from the eyes, and milliseconds. In the session of 2026-12-21 the player showed the gesture for 25 s, hard and
// lightly: 0.34 to 0.97 m a stroke for the two hands together, each doing 0.40 to 0.50 of it, in 230 to 460 ms, the hand in
// front 0.25 to 0.55 below the eyes and at most 0.24 ahead, the other 0.60 to 0.82 below. His punches in turn have the same
// size and share, but both hands stay above 0.40 and the fist goes 0.5 ahead.
constexpr struct {
    float travel = .18f;    // of the two hands together, forward and up: a light jog of the forearms is twice this
    float share = .30f, whole_share = .25f;  // the least part of it that each hand does, on the way and in the end
    float speed = .00045f;  // metres per millisecond, of the two together
    float back = .035f;     // so much the other way begins the next stroke
    float begun = .06f;     // this much already tells the stroke from a punch
    std::uint64_t shortest = 80, longest = 520;
    float chin = -.10f, belt = -.48f, belt_out = .16f;
    float bent = -.68f;  // a hand that comes forward and stays lower than this hangs from a straight arm, as in a walk
    float out = .40f;    // a hand farther ahead than this punches, reaches or points
    float apart = .14f;  // hands nearer to each other than this hold one thing
} kStroke;
constexpr unsigned kStrokes = 2, kLadenStrokes = 3;
constexpr float kAverageMs = 400;
constexpr float kWalk = .0005f;  // metres per millisecond of the head: a player who goes faster walks around the room
constexpr std::uint64_t kWalkMs = 600, kSwayMs = 200;  // that is measured over so long, as a head also sways
constexpr std::uint64_t kLeastWait = 450, kMostWait = 800;
constexpr std::uint64_t kLostMs = 250;
constexpr float kRest = .03f;

Vec3 Level(Vec3 v) { return {v.x, 0, v.z}; }

}  // namespace

void ArmRun::Push(const Point& point) {
    if (count_ == kPoints) {
        std::move(points_.begin() + 1, points_.end(), points_.begin());
        --count_;
    }
    points_[count_++] = point;
}

// Hands that rested or strayed before it take no part in a stroke.
const ArmRun::Point& ArmRun::Start(const Point& end) const {
    const Point* start = &end;
    for (std::size_t i = count_; i-- > 0;) {
        const auto& point = points_[i];
        if (point.time < turned_at_ || end.time - std::min(point.time, end.time) > kStroke.longest) break;
        if (point.time <= end.time && point.Apart() * way_ < start->Apart() * way_) start = &point;
    }
    return *start;
}

// The lesser of the two hands' parts in it, each in its own way.
float ArmRun::Share(const Point& start, const Point& end) const {
    const std::size_t front = way_ > 0 ? 1 : 0, back = 1 - front;
    const float travel = (end.Apart() - start.Apart()) * way_;
    return travel > 0 ? std::min(end.Along(front) - start.Along(front), start.Along(back) - end.Along(back)) / travel : 0;
}

// Once the hands go back the stroke is over, and the next one begins where they were farthest.
void ArmRun::Turn(const Point& now) {
    if ((now.Apart() - farthest_.Apart()) * way_ >= 0) {
        farthest_ = now;
        return;
    }
    if ((farthest_.Apart() - now.Apart()) * way_ < kStroke.back) return;
    if (!counted_ || Share(Start(farthest_), farthest_) < kStroke.whole_share) strokes_ = 0;
    counted_ = false;
    turned_at_ = farthest_.time;
    way_ = -way_;
    farthest_ = now;
}

void ArmRun::Judge(const Point& now, bool laden) {
    const auto& start = Start(now);
    const auto elapsed = now.time - start.time;
    const float travel = (now.Apart() - start.Apart()) * way_;
    const std::size_t front = way_ > 0 ? 1 : 0, back = 1 - front;
    apart_ = travel >= kStroke.begun && travel >= kStroke.speed * static_cast<float>(elapsed) && Share(start, now) >= kStroke.share &&
             now.height[front] <= kStroke.chin && now.out[front] <= kStroke.out;
    against_ = apart_ && now.height[back] <= kStroke.belt && now.out[back] <= kStroke.belt_out;
    if (!against_ || counted_ || travel < kStroke.travel || elapsed < kStroke.shortest || now.height[front] < kStroke.bent) return;
    // Seen from the eyes too, or the whole body turned. And from one place.
    if ((now.Seen() - start.Seen()) * way_ < .5f * travel || Walks(now)) return;
    counted_ = true;
    // The first stroke begins halfway, so its time tells no pace yet.
    wait_ = strokes_ >= 2 ? std::clamp((now.time - stroke_at_) * 17 / 10, kLeastWait, kMostWait) : kMostWait;
    stroke_at_ = now.time;
    if (++strokes_ >= (laden ? kLadenStrokes : kStrokes)) running_ = true;
}

bool ArmRun::Walks(const Point& now) const {
    const Point* before = &now;
    for (std::size_t i = count_; i-- > 0 && now.time - points_[i].time <= kWalkMs;) before = &points_[i];
    const auto passed = now.time - before->time;
    return passed >= kSwayMs && Length(Level(now.head - before->head)) > kWalk * static_cast<float>(passed);
}

// Both hands stay where they are for longer than they do at the end of a stroke of this pace.
bool ArmRun::Resting(const Point& now) const {
    for (std::size_t i = count_; i-- > 0;) {
        for (std::size_t side = 0; side < 2; ++side)
            if (Length(now.hands[side] - points_[i].hands[side]) > kRest) return false;
        if (now.time - points_[i].time >= wait_ / 2) return true;
    }
    return false;
}

bool ArmRun::Follow(std::uint64_t now, const std::optional<Pose>& head, const std::array<std::optional<Vec3>, 2>& hands,
                    bool laden) {
    if (seen_at_ && now == last_) return running_;
    if (now < last_ || (seen_at_ && now - seen_at_ > kLostMs)) Cancel();
    const auto passed = seen_at_ ? now - last_ : 0;
    last_ = now;
    apart_ = against_ = false;
    if (stroke_at_ && now - stroke_at_ > wait_) strokes_ = 0, stroke_at_ = 0, running_ = false;
    if (!head || !hands[0] || !hands[1]) return running_;
    const auto left = *hands[0] - head->position, right = *hands[1] - head->position;
    const auto gaze = Level(Rotate(head->orientation, {0, 0, -1}));
    const float level = Length(gaze);
    if (!std::isfinite(Length(left) + Length(right)) || !(level > .2f)) return running_;  // a head that looks at the feet
    seen_at_ = now;
    // The hands swing about the line from one to the other, which on average does not turn. The eyes may look anywhere.
    across_ = across_ ? *across_ + (Level(right - left) - *across_) * (1 - std::exp(-static_cast<float>(passed) / kAverageMs))
                      : Level(right - left);
    const float width = Length(*across_);
    const auto ahead = Cross({0, 1, 0}, *across_ * (1 / std::max(width, .001f))), eyes = gaze * (1 / level);
    if (width < kStroke.apart || Dot(ahead, eyes) <= 0) {
        Cancel();
        return false;
    }
    const Point point{now, head->position, {left, right}, {Dot(left, ahead), Dot(right, ahead)},
                      {Dot(left, eyes), Dot(right, eyes)}, {left.y, right.y}};
    if (!count_) farthest_ = point, turned_at_ = now;
    Push(point);
    Turn(point);
    Judge(point, laden);
    if (running_ && Resting(point)) strokes_ = 0, stroke_at_ = 0, running_ = false;
    return running_;
}

}  // namespace core
