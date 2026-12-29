#include "decima/bike_bars.h"

#include <cmath>

namespace decima {

BikeBars ReadBikeBars(const DrivenSample& local, const PeoplesMovers& movers,
                      std::optional<std::array<std::uint32_t, 2>> exact) noexcept {
    constexpr std::size_t kThrottle = 0x150, kStick = 0x158;  // of the motorcycle's resource
    if (!local.bike) return {};
    const VehiclePose pose(local, movers);
    if (pose.stage() == VehiclePose::Driver) return {};
    if (pose.stage() == VehiclePose::Resource || !pose.Names(kStick) || !pose.Names(kThrottle)) return {BikeBars::Resource, {}};
    if (pose.stage() == VehiclePose::Model) return {BikeBars::Model, {}};
    if (pose.stage() == VehiclePose::Pose) return {BikeBars::Pose, {}};
    const auto frame = [&](const auto& part) { return part ? JointFrame(pose.body(), part->matrix) : std::nullopt; };
    const auto stick = pose.Find(kStick, exact ? std::optional((*exact)[0]) : std::nullopt);
    const auto twist = pose.Find(kThrottle, exact ? std::optional((*exact)[1]) : std::nullopt);
    const auto bar = frame(stick), throttle = frame(twist);
    if (!bar || !throttle) return {BikeBars::Joints, {}};

    float angle = 0, longitudinal = 0;
    std::array<float, 2> driver{};
    if (!pose.Vehicle(0x584, angle) || !(std::abs(angle) <= .55f) ||
        !pose.Vehicle(0x518, longitudinal) || !std::isfinite(longitudinal) ||
        !pose.Driving(0x08, driver) || !(std::abs(driver[0]) <= 1.01f && std::abs(driver[1]) <= 1.01f) ||
        !pose.Still(*stick) || !pose.Still(*twist)) return {BikeBars::Pose, {}};
    return {BikeBars::Sampled,
            BikeBars::Sample{pose.body(), *bar, *throttle, {stick->index, twist->index}, driver[1], angle, driver[0], longitudinal}};
}

}  // namespace decima
