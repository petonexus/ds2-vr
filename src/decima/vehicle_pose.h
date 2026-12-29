// The joints of the truck or motorcycle that the local player drives, from the active pose of its own model.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/arm_pose.h"
#include "decima/near_camera.h"

namespace decima {

class VehiclePose {
public:
    enum Stage { Driver, Resource, Model, Pose, Open };  // the first thing that was not as it should be, or Open
    struct Part {
        std::uint32_t index;
        std::array<float, 12> matrix;  // in the axes of the vehicle, three rows of four
    };

    VehiclePose(const DrivenSample& local, const PeoplesMovers& movers) noexcept;
    Stage stage() const noexcept { return stage_; }
    const BodyFrame& body() const noexcept { return *body_; }  // of the vehicle itself, once the stage is Pose or Open
    // Whether the resource names a joint at this offset.
    bool Names(std::size_t reference) const noexcept;
    // The one joint that the resource names there. `exact` takes that joint alone, without a search.
    std::optional<Part> Find(std::size_t reference, std::optional<unsigned> exact = {}) const noexcept;
    // Nothing of it changed since it was opened, and this part reads the same.
    bool Still(const Part& part) const noexcept;
    template <class Value> bool Vehicle(std::size_t offset, Value& value) const noexcept;
    template <class Value> bool Driving(std::size_t offset, Value& value) const noexcept;

private:
    using Address = std::uintptr_t;
    using JointId = std::array<std::uint64_t, 2>;
    struct Fields {
        Address skeleton;
        std::uint32_t state, flags;
        Address local, local_end, model, model_end;
        bool operator==(const Fields&) const = default;
    };
    bool Bound() const noexcept;
    Address OwnResource() const noexcept;
    Address OwnModel() const noexcept;
    std::optional<JointId> Id(std::size_t reference) const noexcept;

    Stage stage_ = Driver;
    Address base_ = 0, vehicle_ = 0, driver_ = 0, table_ = 0, resource_ = 0, model_ = 0, joints_ = 0;
    bool bike_ = false;
    unsigned slot_ = 0, count_ = 0;
    Fields pose_{};
    std::optional<BodyFrame> body_;
};

// A joint of the vehicle in the axes that `body` is given in, or nothing when the matrix is no rigid place near it.
std::optional<BodyFrame> JointFrame(const BodyFrame& body, const std::array<float, 12>& matrix) noexcept;

}  // namespace decima
