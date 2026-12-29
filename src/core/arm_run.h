// Both arms swinging as in a run: the hands go forward and up and back and down in turn, against each other. It is measured
// in the room and from the head, so that a turn of the stick, a step, a lean and a turn of the whole body are nothing.
//
//   - One stroke is one hand coming forward while the other goes back, each doing its part. The hand that goes back comes
//     down to the belt, and the one that comes forward stays below the chin and near the body. So a punch, a guard, a throw
//     and a hand at the hip, the ear, the mouth or the shoulder are no stroke, and neither are two hands that hold one thing.
//     It comes up on a bent elbow: arms that hang and swing in a walk are no run.
//   - Two strokes in a row begin the run, about one stride. With something to throw in a hand it takes three, since an arm
//     that winds up and throws makes two. After that each stroke keeps the run for as long as the next one may take at the
//     same pace, and hands that rest end it sooner.
//   - A hand behind the hip is out of the cameras' sight for a moment. That ends nothing by itself.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class ArmRun {
public:
    // Once per frame, with the poses as the room has them, before the stick turns the player. True while the arms run.
    // `laden`: a hand holds something to throw.
    bool Follow(std::uint64_t located_ms, const std::optional<Pose>& head, const std::array<std::optional<Vec3>, 2>& hands,
                bool laden = false);
    void Cancel() { *this = {}; }
    bool running() const { return running_; }
    // After one stroke the hands are on their way against each other again, the hindmost at the belt, or anywhere while the
    // arms run. Such a hand does not punch.
    bool against() const { return running_ ? apart_ : against_ && strokes_ > (counted_ ? 1u : 0u); }

private:
    struct Point {
        std::uint64_t time = 0;
        Vec3 head;
        std::array<Vec3, 2> hands{};                          // from the head
        std::array<float, 2> out{}, seen{}, height{};         // of each: ahead of the body, ahead of the eyes, up
        float Along(std::size_t side) const { return kSlant * (out[side] + height[side]); }
        float Apart() const { return Along(1) - Along(0); }
        float Seen() const { return kSlant * (seen[1] + height[1] - seen[0] - height[0]); }
    };
    static constexpr float kSlant = .7071f;      // the hands swing on an arc, forward and up
    static constexpr std::size_t kPoints = 100;  // 0.8 s at 120 poses a second
    void Push(const Point& point);
    const Point& Start(const Point& end) const;  // where the stroke under way began
    float Share(const Point& start, const Point& end) const;
    void Turn(const Point& now);
    void Judge(const Point& now, bool laden);
    bool Walks(const Point& now) const;
    bool Resting(const Point& now) const;

    std::array<Point, kPoints> points_{};
    std::size_t count_ = 0;
    std::optional<Vec3> across_;  // from the left hand to the right one, level, on average
    float way_ = 1;               // 1 while the right hand comes forward, -1 the left one
    Point farthest_;              // where the hands have got farthest that way
    bool counted_ = false;          // the stroke under way already counts
    unsigned strokes_ = 0;
    std::uint64_t turned_at_ = 0, last_ = 0, seen_at_ = 0, stroke_at_ = 0, wait_ = 0;
    bool running_ = false;
    bool apart_ = false, against_ = false;  // the hands go against each other, and as in a swing
};

}  // namespace core
