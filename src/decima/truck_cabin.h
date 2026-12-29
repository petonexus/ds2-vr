#pragma once

#include "decima/arm_pose.h"
#include "decima/near_camera.h"

namespace decima {

struct TruckCabin {
    enum State { Driver, Resource, Model, Pose, Stick, Sampled };
    State state = Driver;
    struct Sample {
        BodyFrame truck, stick;
        std::uint32_t index;
        float steering, angle, drive, longitudinal;
    };
    std::optional<Sample> sample;
};

// Read the exact Stick from the active model of the still-bound local truck.
TruckCabin ReadTruckCabin(const DrivenSample& local, const PeoplesMovers& movers) noexcept;
// The same from the measured joint alone, or nothing.
std::optional<TruckCabin::Sample> ReadTruckStick(const DrivenSample& local, const PeoplesMovers& movers) noexcept;

// From the driver's root, in the root's own axes, which lean with the cab: the Stick joint, and the cap of the lever at rest.
// Within 4 mm parked and leaning, 9 mm with the lever pushed (S042/024).
inline constexpr core::Vec3 kStickFromDriver{.285f, .296f, .152f}, kCapFromDriver{.289f, .316f, .304f};
// The cap from the joint, in the joint's axes. The archived stereo cap is about 15 cm above this Stick.
inline constexpr core::Vec3 kCapFromStick{.004f, .020f, .152f};
// The grip cap in the world, on the truck whose native joint is the measured one.
std::optional<std::array<double, 3>> TruckHandle(const TruckCabin::Sample& cab) noexcept;

}  // namespace decima
