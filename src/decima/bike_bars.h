// The handlebar of the motorcycle that the local player rides, from the active pose of its own model.
#pragma once

#include "decima/vehicle_pose.h"

namespace decima {

struct BikeBars {
    enum State { Driver, Resource, Model, Pose, Joints, Sampled };
    State state = Driver;
    struct Sample {
        BodyFrame bike, bar, throttle;  // the bike itself, the bar that turns with the front wheel, and its right grip
        std::array<std::uint32_t, 2> index;  // of the bar and of the throttle
        float steering, angle, drive, longitudinal;  // from -1 to 1, radians, from -1 to 1, and the game's own signed value
    };
    std::optional<Sample> sample;
};

// `exact` names the joints of an earlier reading, which are then read without a search.
BikeBars ReadBikeBars(const DrivenSample& local, const PeoplesMovers& movers,
                      std::optional<std::array<std::uint32_t, 2>> exact = {}) noexcept;

}  // namespace decima
