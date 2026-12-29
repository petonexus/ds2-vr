// How far the fingers of a hand are closed, from the controller that the player holds.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace core {

// Each from 0, open and at rest, to 1, closed.
struct HandCurl {
    float index = 0;
    float grip = 0;   // the middle, ring and little finger
    float thumb = 0;  // down on the controller, and below zero up from it: -1 is a thumb held up
    float ring = 0, little = 0;  // how much farther than `grip` these two go, below zero for less: round a thing of its own shape
};

// How far they go round the magazine that the hand carries, round the handle of a bolt, round a bar of a ladder, and over an
// edge that the hand holds.
inline constexpr HandCurl kAroundMagazine{.7f, .7f, .7f}, kAroundBolt{.95f, .95f, .85f}, kAroundRung{.85f, .85f, .85f},
                          kOverLedge{.55f, .55f, .5f};
// A fist with its thumb up, as his own hand is on the controller while he gives a like.
inline constexpr HandCurl kThumbUpCurl{1, 1, -1};

// The whole hand closes round `held` as far as the grip of the controller does. The index finger and the thumb come along,
// although the player presses neither the trigger nor a button, and all of them open with the grip again.
inline HandCurl Around(const HandCurl& controller, const HandCurl& held) {
    const float part = std::clamp(controller.grip / .8f, 0.f, 1.f);
    const auto finger = [&](float own, float round) { return own + (round - own) * part; };
    return {finger(controller.index, held.index), finger(controller.grip, held.grip), finger(controller.thumb, held.thumb),
            held.ring * part, held.little * part};
}

// From `from` toward `to` after `passed_ms`: two thirds of the way in `follow_ms`, whatever the rate of the steps.
float Eased(float from, float to, float passed_ms, float follow_ms);

// Fingers take a moment to move. A touch is either there or not, and a frame can miss a sample, so nothing may jump.
class CurlSmoother {
public:
    // `now` is in milliseconds. The first step, and the first after Reset, gives the target itself.
    HandCurl Step(std::uint64_t now, const HandCurl& target);
    void Reset() { last_.reset(); }

private:
    std::optional<std::uint64_t> last_;
    HandCurl curl_;
};

}  // namespace core
