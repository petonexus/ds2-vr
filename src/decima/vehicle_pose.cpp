#include "decima/vehicle_pose.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "decima/memory.h"

namespace decima {
namespace {

using Matrix = std::array<float, 12>;
struct Joint {
    std::array<std::uint64_t, 2> id;
    std::array<std::byte, 16> names_and_parent;
};
static_assert(sizeof(Joint) == 0x20);

}  // namespace

std::optional<BodyFrame> JointFrame(const BodyFrame& body, const Matrix& matrix) noexcept {
    const core::Vec3 translation{matrix[3], matrix[7], matrix[11]};
    if (!(core::Length(translation) <= 12)) return {};
    const auto world = [&](core::Vec3 v) { return body.right * v.x + body.forward * v.y + body.up * v.z; };
    const auto origin = world(translation);
    auto point = body.position;
    point[0] += origin.x;
    point[1] += origin.y;
    point[2] += origin.z;
    const auto x = world({matrix[0], matrix[4], matrix[8]});
    const auto y = world({matrix[1], matrix[5], matrix[9]});
    const auto z = world({matrix[2], matrix[6], matrix[10]});
    const auto unit = [](core::Vec3 axis) { return std::abs(core::Length(axis) - 1) < .02f; };
    if (!(unit(x) && unit(y) && unit(z) && core::Length(core::Cross(x, y) - z) < .03f)) return {};
    return BodyFrame{point, x, y, z};
}

bool VehiclePose::Bound() const noexcept {
    Address table = 0, binding = 0;
    unsigned kind = 0, mode = 0, bound = 0;
    return vehicle_ && driver_ && table_ && ReadMemory(vehicle_, table) && table == table_ &&
           ReadMemory(vehicle_ + 0x490, kind) && kind == (bike_ ? 2u : 1u) && ReadMemory(vehicle_ + 0x4E4, mode) && mode == 2 &&
           ReadMemory(vehicle_ + 0x4FC, bound) && bound == 1 && ReadMemory(vehicle_ + 0x5C0, binding) && binding == driver_ &&
           ReadMemory(driver_, table) && table == base_ + 0x325E2A0 &&
           ReadMemory(driver_ + 0x30, binding) && binding == vehicle_;
}

VehiclePose::Address VehiclePose::OwnResource() const noexcept {
    Address link = 0, resource = 0, table = 0;
    std::array<Address, 2> ref{};
    if (ReadMemory(vehicle_ + 0x68, link) && link && ReadMemory(link, ref) && ref[0] &&
        (ref[1] & (Address{1} << 59)) && ReadMemory(ref[0] + 0x20, resource) && resource &&
        ReadMemory(resource, table) && table == base_ + (bike_ ? 0x33AB948 : 0x33AF710)) return resource;
    return 0;
}

VehiclePose::Address VehiclePose::OwnModel() const noexcept {
    Address model = 0, owner = 0, table = 0;
    if (ReadMemory(vehicle_ + 0xC8, model) && model && ReadMemory(model, table) && table == base_ + 0x312F898 &&
        ReadMemory(model + 0x48, owner) && owner == vehicle_) return model;
    return 0;
}

VehiclePose::VehiclePose(const DrivenSample& local, const PeoplesMovers& movers) noexcept
    : base_(reinterpret_cast<Address>(GetModuleHandleW(nullptr))), vehicle_(reinterpret_cast<Address>(local.entity)),
      driver_(local.driver), table_(movers.vehicles[local.bike ? 1 : 0]), bike_(local.bike) {
    if (!base_ || !Bound()) return;
    stage_ = Resource;
    if (!(resource_ = OwnResource())) return;
    stage_ = Model;
    model_ = OwnModel();
    body_ = ReadEntityFrame(local.entity);
    if (!model_ || !body_) return;
    stage_ = Pose;
    unsigned capacity = 0;
    Address table = 0;
    if (!ReadMemory(model_ + 0x230, slot_) || slot_ > 1) return;
    if (!ReadMemory(model_ + 0xF0 + 0xB0 * slot_, pose_) || pose_.state != 3 || !pose_.skeleton ||
        !ReadMemory(pose_.skeleton, table) || table != base_ + 0x344B558 ||
        !ReadMemory(pose_.skeleton + 0x30, count_) || !count_ || count_ > kMaxJoints ||
        !ReadMemory(pose_.skeleton + 0x34, capacity) || capacity < count_ ||
        !ReadMemory(pose_.skeleton + 0x38, joints_) || !joints_ ||
        !pose_.model || pose_.model_end <= pose_.model || pose_.model_end - pose_.model != count_ * sizeof(Matrix)) return;
    stage_ = Open;
}

std::optional<VehiclePose::JointId> VehiclePose::Id(std::size_t reference) const noexcept {
    Address named = 0;
    JointId id{};
    if (stage_ < Model || !ReadMemory(resource_ + reference, named) || !named || !ReadMemory(named + 0x10, id) || id == JointId{}) return {};
    return id;
}

bool VehiclePose::Names(std::size_t reference) const noexcept { return Id(reference).has_value(); }

std::optional<VehiclePose::Part> VehiclePose::Find(std::size_t reference, std::optional<unsigned> exact) const noexcept {
    const auto id = Id(reference);
    if (stage_ != Open || !id) return {};
    Part part{};
    if (exact) {
        Joint joint;
        part.index = *exact;
        if (part.index >= count_ || !ReadMemory(joints_ + part.index * sizeof(Joint), joint) || joint.id != *id) return {};
    } else {
        std::array<Joint, kMaxJoints> joints;
        if (!ReadMemory(joints_, joints.data(), count_ * sizeof(Joint))) return {};
        const auto end = joints.begin() + count_;
        const auto same = [&](const Joint& joint) { return joint.id == *id; };
        const auto found = std::find_if(joints.begin(), end, same);
        if (found == end || std::any_of(found + 1, end, same)) return {};
        part.index = static_cast<unsigned>(found - joints.begin());
    }
    if (!ReadMemory(pose_.model + part.index * sizeof(Matrix), part.matrix)) return {};
    return part;
}

bool VehiclePose::Still(const Part& part) const noexcept {
    Fields current{};
    unsigned slot = 0;
    Matrix check{};
    return stage_ == Open && ReadMemory(model_ + 0x230, slot) && slot == slot_ && ReadMemory(model_ + 0xF0 + 0xB0 * slot_, current) &&
           current == pose_ && ReadMemory(pose_.model + part.index * sizeof(Matrix), check) && check == part.matrix &&
           OwnModel() == model_ && OwnResource() == resource_ && Bound();
}

template <class Value> bool VehiclePose::Vehicle(std::size_t offset, Value& value) const noexcept { return ReadMemory(vehicle_ + offset, value); }
template <class Value> bool VehiclePose::Driving(std::size_t offset, Value& value) const noexcept { return ReadMemory(driver_ + offset, value); }
template bool VehiclePose::Vehicle(std::size_t, float&) const noexcept;
template bool VehiclePose::Driving(std::size_t, float&) const noexcept;
template bool VehiclePose::Driving(std::size_t, std::array<float, 2>&) const noexcept;

}  // namespace decima
