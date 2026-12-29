#include "decima/truck_cabin.h"

#include <cmath>

#include "decima/vehicle_pose.h"

namespace decima {
namespace {

constexpr unsigned kMeasuredStick = 28;
constexpr std::size_t kStick = 0x170;  // of the truck's resource

TruckCabin ReadCabin(const DrivenSample& local, const PeoplesMovers& movers, std::optional<unsigned> exact_index) noexcept {
    if (local.bike) return {};
    const VehiclePose pose(local, movers);
    if (pose.stage() == VehiclePose::Driver) return {};
    if (pose.stage() == VehiclePose::Resource || !pose.Names(kStick)) return {TruckCabin::Resource, {}};
    if (pose.stage() == VehiclePose::Model) return {TruckCabin::Model, {}};
    if (pose.stage() == VehiclePose::Pose) return {TruckCabin::Pose, {}};
    const auto part = pose.Find(kStick, exact_index);
    const auto stick = part ? JointFrame(pose.body(), part->matrix) : std::nullopt;
    if (!stick) return {TruckCabin::Stick, {}};

    float angle = 0, longitudinal = 0;
    std::array<float, 2> driver{};
    if (!pose.Vehicle(0x584, angle) || !(std::abs(angle) <= .55f) ||
        !pose.Vehicle(0x518, longitudinal) || !std::isfinite(longitudinal) ||
        !pose.Driving(0x08, driver) || !(std::abs(driver[0]) <= 1.01f && std::abs(driver[1]) <= 1.01f) ||
        !pose.Still(*part)) return {TruckCabin::Pose, {}};
    return {TruckCabin::Sampled, TruckCabin::Sample{pose.body(), *stick, part->index, driver[1], angle, driver[0], longitudinal}};
}

}  // namespace

TruckCabin ReadTruckCabin(const DrivenSample& local, const PeoplesMovers& movers) noexcept {
    return ReadCabin(local, movers, {});
}

std::optional<std::array<double, 3>> TruckHandle(const TruckCabin::Sample& cab) noexcept {
    if (cab.index != kMeasuredStick) return {};
    const auto& stick = cab.stick;
    const auto cap = stick.right * kCapFromStick.x + stick.forward * kCapFromStick.y + stick.up * kCapFromStick.z;
    return std::array{stick.position[0] + cap.x, stick.position[1] + cap.y, stick.position[2] + cap.z};
}

std::optional<TruckCabin::Sample> ReadTruckStick(const DrivenSample& local, const PeoplesMovers& movers) noexcept {
    return ReadCabin(local, movers, kMeasuredStick).sample;
}

}  // namespace decima
