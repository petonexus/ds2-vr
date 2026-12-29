// Where the truck's lever is drawn, for the glove that holds it and for the eyes above it.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "core/arm_ik.h"
#include "decima/truck_cabin.h"
#include "ds2/arm_torso.h"

namespace ds2 {

struct LocalCab {
    const void* truck;
    decima::TruckCabin::Sample sample;
};

// The cap and the lever's own axes, in the model of the driver.
struct Lever {
    core::Vec3 cap = decima::kCapFromDriver, right{1, 0, 0}, forward{0, 1, 0}, up{0, 0, 1};
};

// Where the palm is on the shaft, in metres under the cap, and the controller of a right hand that is closed round it there. He held
// his own there with an open glove (20261222, 15:57 to 16:06 of the recording): the thumb up along the shaft, the palm to the left
// and the back of the hand to the right, 6.6 to 7.5 cm under the cap. The head with the buttons stays free above the glove. The
// hand keeps this place as one on a handlebar does, whatever its controller does, and tilts with the lever.
constexpr float kGripUnderCap = .07f;
inline core::Pose GripOn(const Lever& lever, const ArmAnchor& anchor) {
    const auto axis = [&](core::Vec3 own) {
        const auto v = lever.right * own.x + lever.forward * own.y + lever.up * own.z;
        return core::Vec3{core::Dot(v, anchor.right), core::Dot(v, anchor.up), core::Dot(v, anchor.back)};
    };
    constexpr core::Vec3 shaft{.026f, .130f, .991f};  // from the joint to the cap
    const auto turn = core::FromAxes(axis({.860f, -.508f, .044f}), axis({-.509f, -.851f, .125f}), axis(shaft * -1.f));
    // The thumb, middle and ring digits put the closed grip centre inside the palm target.
    // Offset from that target in the controller's axes, measured in S048/003.
    constexpr core::Vec3 contact{-.025f, -.020f, .004f};
    return {turn, anchor.FromEyes(lever.cap) - axis(shaft) * kGripUnderCap - core::Rotate(turn, contact)};
}

// The cap of the lever in the axes of the driver's root. Seat and lever ride on the same cab, which leans 14 cm and more over the
// truck's own frame as it speeds up and brakes. Their places in the world can also be read a frame of travel apart, 28 cm at
// 10 m/s. So the lever has one place before the driver, and only its own tilt moves the cap.
class CabLever {
public:
    std::optional<Lever> Follow(const std::optional<LocalCab>& cab, const decima::BodyFrame& driver, std::uint64_t now) {
        constexpr std::uint64_t kSameRide = 500;  // ms without a reading: the pose is written while it is read
        constexpr float kOnMount = .06f, kUpright = .8f;
        if (cab && cab->truck != truck_) *this = {};
        if (cab) {
            const auto& stick = cab->sample.stick;
            truck_ = cab->truck;
            seen_ = now;
            apart_ = core::Length(driver.Point(stick.position) - decima::kStickFromDriver);
            // One reading at the measured place, with the truck still, says that this cab is the measured one, also after a pause
            // of the game while it goes.
            mounted_ |= apart_ < kOnMount;
            const Lever tilted{{}, driver.Direction(stick.right), driver.Direction(stick.forward), driver.Direction(stick.up)};
            if (tilted.up.z > kUpright) {
                const auto& cap = decima::kCapFromStick;
                lever_ = tilted;
                lever_.cap = decima::kStickFromDriver + tilted.right * cap.x + tilted.forward * cap.y + tilted.up * cap.z;
            }
        }
        return mounted_ && now >= seen_ && now - seen_ <= kSameRide ? std::optional(lever_) : std::nullopt;
    }
    float apart() const { return apart_; }  // metres between the joint and its place, in the last reading

private:
    const void* truck_ = nullptr;
    std::uint64_t seen_ = 0;
    bool mounted_ = false;
    float apart_ = 0;
    Lever lever_;
};

// The eyes of a driver whose native camera sits `seat` metres over the root. The view stays level while the cab leans, so eyes
// that only sit still in the cab see the lever swing by: 12 cm ahead for 8 degrees of gas. They keep their place over the lever
// instead, as a driver does who stays upright. A truck on its side takes the eyes with it.
inline std::array<double, 3> EyesOverLever(const decima::BodyFrame& driver, double seat) {
    constexpr float kUpright = .6f, kTipping = 1.6f, kOver = 2.6f;  // radians
    const auto& lever = decima::kCapFromDriver;
    const auto world = [&](core::Vec3 v) { return driver.right * v.x + driver.forward * v.y + driver.up * v.z; };
    const float lean = std::acos(std::clamp(driver.up.z, -1.f, 1.f));
    const float turn = std::min(lean, kUpright) * std::clamp((kOver - lean) / (kOver - kTipping), 0.f, 1.f);
    core::Quat upright;
    if (const auto axis = core::Cross(driver.up, {0, 0, 1}); turn > 0 && core::Length(axis) > 0) {
        const auto about = axis * (std::sin(turn / 2) / core::Length(axis));
        upright = {about.x, about.y, about.z, std::cos(turn / 2)};
    }
    const auto eyes = world(lever) + core::Rotate(upright, world(core::Vec3{0, 0, static_cast<float>(seat)} - lever));
    return {driver.position[0] + eyes.x, driver.position[1] + eyes.y, driver.position[2] + eyes.z};
}

}  // namespace ds2
