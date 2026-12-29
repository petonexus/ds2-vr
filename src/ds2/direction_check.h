// Where the player goes against where they look, and how the eyes move in the cab. Only for the report of a headset test.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/pose.h"

namespace ds2 {

// Radians to the left of the world's +Y. `look` has the head in it. `held` is the direction the game's camera kept after its
// update, empty while its parameter set is not one of walking and the mod therefore cannot turn it. `ride_base` is where the
// vehicle points, or pointed when the player got off, while the game keeps that under its direction.
struct DirectionSample {
    std::uint64_t tick = 0;
    double x = 0, y = 0;
    float look = 0, camera = 0, body = 0;
    std::optional<float> held;
    bool steered = false;
    std::optional<float> ride_base;
};

class DirectionCheck {
public:
    static constexpr double kStep = 0.5;  // metres between two answers
    static constexpr std::uint64_t kSlowest = 1500;

    void Follow(const DirectionSample& now) {
        if (!from_ || now.tick < from_->tick || now.tick - from_->tick > kSlowest) {
            from_ = now;
            return;
        }
        const double x = now.x - from_->x, y = now.y - from_->y, metres = std::hypot(x, y);
        if (metres < kStep) return;
        const auto off = [&](float heading) {
            return static_cast<int>(std::lround(std::remainder(heading - now.look, 6.2831853f) * 57.29578f));
        };
        latest_ = {now.tick, metres, off(static_cast<float>(std::atan2(-x, y))), off(now.camera), off(now.body),
                   now.held ? std::optional(off(*now.held)) : std::nullopt, now.steered,
                   now.ride_base ? std::optional(off(*now.ride_base)) : std::nullopt};
        if (!steps_++) first_ = latest_;
        if (std::abs(latest_.camera) > std::abs(worst_.camera)) worst_ = latest_;
        from_ = now;
    }

    std::string Text() const {
        if (!steps_) return "null";
        return core::Json().Add("steps", steps_).Raw("first", Row(first_)).Raw("latest", Row(latest_))
            .Raw("worst_camera", Row(worst_)).Text();
    }

private:
    // Degrees to the left of the look.
    struct Step {
        std::uint64_t tick = 0;
        double metres = 0;
        int travel = 0, camera = 0, body = 0;
        std::optional<int> held;
        bool steered = false;
        std::optional<int> ride_base;
    };
    static std::string Row(const Step& step) {
        return core::Json().Add("tick_ms", step.tick).Add("metres", step.metres).Add("travel_off_look", step.travel)
            .Add("camera_off_look", step.camera).Add("body_off_look", step.body)
            .Raw("held_off_look", step.held ? std::to_string(*step.held) : "null").Add("steered", step.steered)
            .Raw("ride_base_off_look", step.ride_base ? std::to_string(*step.ride_base) : "null").Text();
    }
    std::optional<DirectionSample> from_;
    std::uint64_t steps_ = 0;
    Step first_, latest_, worst_;
};

// After the board the game can go on adding the ride's own yaw to the direction it is given, so its camera, the body and the
// walk all go aside of the look by the same angle (S049/003: 74 degrees, before and after a turn). decima::WriteLook
// takes the ride's base off as it writes. This one is for an angle that it did not find there: it measures it from the
// direction written and the camera that came of it. What is written does not change the measure.
class LookBase {
public:
    static constexpr int kFrames = 12;
    void Arm() { *this = {}; armed_ = true; }
    void Clear() { *this = {}; }
    float base() const { return base_; }  // radians to the left, to take off the next direction written

    void Follow(float camera, float written) {
        constexpr float kSteady = .052f, kSame = .087f;  // 3 and 5 degrees
        constexpr int kChanges = 3;
        if (!armed_) return;
        const auto wrapped = [](float angle) { return std::remainder(angle, 6.2831853f); };
        const float off = wrapped(camera - written);
        if (!count_ || std::abs(wrapped(off - seen_)) > kSteady) {
            seen_ = off;
            count_ = 1;
            return;
        }
        if (++count_ < kFrames) return;
        count_ = 0;
        if (std::abs(wrapped(seen_ - base_)) < kSame) return;
        // A camera that does not answer to what is written gives another angle each time. Leave that one alone.
        if (++changes_ > kChanges) Clear();
        else base_ = std::abs(seen_) < kSame ? 0 : seen_;
    }

private:
    bool armed_ = false;
    float base_ = 0, seen_ = 0;
    int count_ = 0, changes_ = 0;
};

struct CabEyes {
    core::Vec3 eyes;   // the neutral eyes in the truck's own frame
    core::Vec3 lever;  // the joint of the lever from those eyes: right, ahead and up, level, with the front of the truck
    float pitch;       // of the truck
};

// How far the neutral eyes and their heading went in the truck's own frame since the player got in, and the lever before the
// eyes. The cab leans over that frame and the eyes stay over the lever, so some centimetres of gas and brakes belong to the
// eyes. The heading and the lever should not move.
class CabCheck {
public:
    void Follow(const std::optional<CabEyes>& cab, float heading) {
        ++frames_;
        if (!cab) {
            ++no_cab_;
            return;
        }
        const float pitch = cab->pitch;
        if (!eyes_.low) pitch_low_ = pitch_high_ = pitch;
        eyes_.Add(cab->eyes);
        lever_.Add(cab->lever);
        // The view itself turns to the front of the cab as the ride starts.
        constexpr std::uint64_t kTurnIn = 150;
        if (frames_ <= kTurnIn) zero_ = heading;
        const float turn = std::remainder(heading - zero_, 6.2831853f);
        turn_low_ = std::min(turn_low_, turn), turn_high_ = std::max(turn_high_, turn);
        pitch_low_ = std::min(pitch_low_, pitch), pitch_high_ = std::max(pitch_high_, pitch);
    }

    std::string Text() const {
        if (!frames_) return "null";
        const auto size = eyes_.Size(), reach = lever_.Size();
        return core::Json().Add("frames", frames_).Add("frames_without_cab", no_cab_).Add("eyes_right_cm", size.x * 100.)
            .Add("eyes_ahead_cm", size.y * 100.).Add("eyes_up_cm", size.z * 100.).Add("lever_right_cm", reach.x * 100.)
            .Add("lever_ahead_cm", reach.y * 100.).Add("lever_up_cm", reach.z * 100.)
            .Add("heading_deg", (turn_high_ - turn_low_) * 57.29578).Add("cab_pitch_deg", (pitch_high_ - pitch_low_) * 57.29578).Text();
    }

private:
    struct Box {
        std::optional<core::Vec3> low;
        core::Vec3 high;
        void Add(core::Vec3 at) {
            if (!low) low = high = at;
            low = {std::min(low->x, at.x), std::min(low->y, at.y), std::min(low->z, at.z)};
            high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
        }
        core::Vec3 Size() const { return low ? high - *low : core::Vec3{}; }
    };
    std::uint64_t frames_ = 0, no_cab_ = 0;
    Box eyes_, lever_;
    float zero_ = 0, turn_low_ = 0, turn_high_ = 0, pitch_low_ = 0, pitch_high_ = 0;
};

// The right hand on the lever: how far from it the glove was drawn, and how far the joint was read from its place before the
// driver. The second says whether the truck and its driver are read a frame of travel apart.
class LeverCheck {
public:
    void Follow(float missed, float apart) {
        ++frames_;
        missed_ = std::max(missed_, missed), apart_ = std::max(apart_, apart);
    }
    void Lose() { ++lost_; }
    std::string Text() const {
        return core::Json().Add("frames", frames_).Add("frames_without_lever", lost_).Add("hand_off_cm", missed_ * 100.)
            .Add("joint_read_off_cm", apart_ * 100.).Text();
    }

private:
    std::uint64_t frames_ = 0, lost_ = 0;
    float missed_ = 0, apart_ = 0;
};

}  // namespace ds2
