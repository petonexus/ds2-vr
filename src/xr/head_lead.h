// Where the head will look when a picture is seen. A picture carries the head of the loop that it was asked for. OFXR shows it some
// eight pulses of 90 Hz later, behind the frames it makes up before it, so in a turn of 100 degrees/s the picture lay nine degrees
// behind the head. The headset turns it to the newest look, and the side that the picture then lacks stays black.
#pragma once

#include <openxr/openxr.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

#include "xr/convert.h"

namespace xr {

class HeadLead {
public:
    // Once for each frame with located eyes. The time is the one that they were asked for.
    void Follow(const std::array<XrView, 2>& views, XrTime time, std::uint64_t epoch, bool tracked) {
        const auto last = std::exchange(last_, tracked && time > 0 ? Look{time, epoch, ToCore(views[0].pose).orientation} : Look{});
        const auto passed = last_.time - last.time;
        const auto before = std::exchange(newest_, {});
        turn_ = {};
        if (!last_.time || !last.time || epoch != last.epoch || passed <= 0 || passed > kPause) return;
        usual_ = usual_ ? usual_ + (passed - usual_) / 8 : passed;
        const auto step = core::Multiply(core::Conjugate(last.at), last_.at);
        const float sine = std::sqrt(step.x * step.x + step.y * step.y + step.z * step.z);
        const float angle = 2 * std::atan2(sine, std::abs(step.w));
        if (!(sine > 1e-6f && angle < kMost)) return;
        newest_ = core::Vec3{step.x, step.y, step.z} * (std::copysign(angle, step.w) / sine / Seconds(passed));
        turn_ = Sure(newest_, before);
    }

    // These eyes, looking where the head will look by then if it goes on turning as it does. The middle between them stays: a guessed
    // place would shake what stands near, and the headset cannot put that right as it does with a turn.
    // `seconds`: how far ahead, where somebody measures it (the mod's own frames). 0: as OFXR needs it.
    std::array<XrPosef, 2> Eyes(const std::array<XrView, 2>& views, float seconds = 0) const {
        std::array<XrPosef, 2> out{views[0].pose, views[1].pose};
        const float lead = seconds > 0 ? seconds : std::min(kLoops * Seconds(usual_), kLongest);
        const float speed = core::Length(turn_), angle = std::min(speed * lead, kMost);
        if (!(angle > 0)) return out;
        const auto axis = turn_ * (std::sin(angle / 2) / speed);
        const auto eyes = ToEyes(views);
        const auto head = core::HeadFromEyes(eyes);
        const auto turned = core::Multiply(head.orientation, {axis.x, axis.y, axis.z, std::cos(angle / 2)});
        const auto change = core::Multiply(turned, core::Conjugate(head.orientation));
        for (const auto eye : {0, 1}) {
            const auto& from = eye ? eyes.right : eyes.left;
            const auto q = core::Multiply(change, from.orientation);
            const auto p = head.position + core::Rotate(change, from.position - head.position);
            out[eye] = {{q.x, q.y, q.z, q.w}, {p.x, p.y, p.z}};
        }
        return out;
    }

    // Radians a second, of the last step.
    float speed() const { return core::Length(newest_); }

private:
    // Seven pulses of a loop of three. In his sessions of 21 and 22 December that left the least open: the eight or nine that pass
    // are more, but a longer guess overshoots when the head stops.
    static constexpr float kLoops = 7.f / 3, kLongest = .08f;  // seconds
    static constexpr float kMost = .35f;                       // 20 degrees
    static constexpr XrDuration kPause = 100'000'000;
    // The guess is some two and a half times the last step, so it made every small unevenness of the head bigger. In his session of
    // 22 December a head below 5 degrees/s was drawn with five times its own shake, and in two calm seconds it turned back 4 times
    // and the picture 41. So: the mean of two steps, nothing below 10 degrees/s and all of it from 30. From 60 to 120 the last step
    // takes over, because the black edge shows there.
    static constexpr float kCalm = .175f, kSure = .524f, kQuick = 1.05f, kFast = 2.1f;
    static core::Vec3 Sure(core::Vec3 now, core::Vec3 before) {
        const auto mean = (now + before) * .5f;
        const float speed = core::Length(mean), last = core::Length(now), least = std::min(speed, last);
        if (!(least > kCalm)) return {};
        const auto turn = mean + (now - mean) * std::clamp((speed - kQuick) / (kFast - kQuick), 0.f, 1.f);
        const float fits = std::min(1.f, last / std::max(core::Length(turn), 1e-6f));  // a head that stops is not carried on
        return turn * (fits * std::min((least - kCalm) / (kSure - kCalm), 1.f));
    }
    static float Seconds(XrDuration time) { return static_cast<float>(time) * 1e-9f; }

    struct Look {
        XrTime time = 0;
        std::uint64_t epoch = 0;
        core::Quat at{};
    } last_;
    XrDuration usual_ = 0;
    core::Vec3 newest_{}, turn_{};  // radians a second about the head's own axes: of the last step, and what the guess goes on with
};

}  // namespace xr
