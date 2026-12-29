#include "decima/odradek_arm.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/arm_pose.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr Address kTable = 0x323B9B8, kRecord = 0x434D020;  // DSOdradekArmComponent
constexpr unsigned kSize = 0x420;
constexpr std::size_t kEntity = 0x48, kAnimation = 0x9C, kSensor = 0xF8, kAtCamera = 0x416, kFirstPerson = 0x417;
constexpr std::size_t kState = 0xC8, kOwnRotation = 0x340, kParent = 0x80;
constexpr std::uint8_t kToParent = 0x20, kTurned = 0x40, kAims = 0x80;
constexpr std::size_t kTarget = 0x280;  // three doubles
constexpr Address kMoverRecord = 0x41EF360;  // AttachToHelperMover
constexpr unsigned kMoverSize = 0x280;
constexpr std::size_t kMover = 0xC0, kOffset = 0x60, kPlain = 0x40;  // of an entity; of the mover: 4 x 4 floats; whether it is none

bool IsArm(const void* arm, const OdradekArmType& type) noexcept {
    Address table = 0;
    return ReadMemory(reinterpret_cast<Address>(arm), table) && table == type.table &&
           IsPrimaryTable(type.table, type.record, kSize);
}

}  // namespace

OdradekArmType GameOdradekArm() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return {base + kTable, base + kRecord, base + kMoverRecord};
}

std::optional<OdradekHang> OdradekHang::Read(const void* arm, const OdradekArmType& type) noexcept {
    const auto at = reinterpret_cast<Address>(arm);
    Address entity = 0, mover = 0, table = 0, sensor = 0, end = 0;
    std::array<std::array<float, 4>, 4> offset{};
    if (!type.mover || !IsArm(arm, type) || !ReadMemory(at + kEntity, entity) || !entity || !ReadMemory(entity + kMover, mover) || !mover ||
        !ReadMemory(mover, table) || !IsPrimaryTable(table, type.mover, kMoverSize) || !ReadMemory(mover + kOffset, offset) ||
        !ReadMemory(at + kSensor, sensor) || !sensor || !ReadMemory(sensor + kEntity, end) || !end) return {};
    const auto frame = ReadEntityFrame(reinterpret_cast<const void*>(entity)), last = ReadEntityFrame(reinterpret_cast<const void*>(end));
    if (!frame || !last) return {};
    OdradekHang hang;
    // The arm's axes are the rows of the offset, along those of the joint.
    const std::array axes{frame->right, frame->forward, frame->up};
    for (std::size_t row = 0; row < 3; ++row) {
        const core::Vec3 turn{offset[row][0], offset[row][1], offset[row][2]};
        if (!(std::abs(core::Dot(turn, turn) - 1) < 0.01f)) return {};
        for (std::size_t axis = 0; axis < 3; ++axis) hang.joint_[axis] = hang.joint_[axis] + axes[row] * offset[row][axis];
    }
    hang.place_ = {offset[3][0], offset[3][1], offset[3][2]};
    if (!std::isfinite(core::Length(hang.place_))) return {};
    hang.sensor_ = last->position;
    hang.offset_ = mover + kOffset;
    return hang;
}

core::Vec3 OdradekHang::shift() const noexcept { return joint_[0] * place_.x + joint_[1] * place_.y + joint_[2] * place_.z; }

void OdradekHang::Shift(core::Vec3 world) const noexcept {
    const std::array place{core::Dot(world, joint_[0]), core::Dot(world, joint_[1]), core::Dot(world, joint_[2])};
    if (!offset_ || !std::isfinite(core::Length(world))) return;
    std::memcpy(reinterpret_cast<void*>(offset_ + 0x30), place.data(), sizeof place);
    *reinterpret_cast<std::uint8_t*>(offset_ + kPlain) = 0;
}

FirstPersonAside::FirstPersonAside(void* arm, const OdradekArmType& type) noexcept {
    std::uint8_t value = 0;
    auto* flag = static_cast<std::uint8_t*>(arm) + kFirstPerson;
    if (!IsArm(arm, type) || !ReadMemory(reinterpret_cast<Address>(flag), value) || !value) return;
    value_ = value;
    flag_ = flag;
    *flag_ = 0;
}

FirstPersonAside::~FirstPersonAside() {
    if (flag_) *flag_ = value_;
}

ParentTurned::ParentTurned(void* arm, const OdradekArmType& type, const void* parent, float left) noexcept {
    const auto at = reinterpret_cast<Address>(arm);
    std::uint8_t state = 0;
    Address entity = 0, above = 0;
    core::Quat own;
    if (!parent || !std::isfinite(left) || !IsArm(arm, type) || !ReadMemory(at + kState, state) || !(state & kToParent) ||
        !ReadMemory(at + kEntity, entity) || !entity || !ReadMemory(entity + kParent, above) ||
        above != reinterpret_cast<Address>(parent) || !ReadMemory(at + kOwnRotation, own) ||
        !(std::abs(own.x * own.x + own.y * own.y + own.z * own.z + own.w * own.w - 1) < 0.01f)) return;
    value_ = own;
    own_ = static_cast<std::uint8_t*>(arm) + kOwnRotation;
    const auto turned = core::Multiply({0, 0, std::sin(left / 2), std::cos(left / 2)}, own);
    std::memcpy(own_, &turned, sizeof turned);
}

ParentTurned::~ParentTurned() {
    if (own_) std::memcpy(own_, &value_, sizeof value_);
}

bool BodyDrawn(const void* player) noexcept {
    constexpr Address kModelControl = 0x5720, kModelTable = 0x324B8D8;  // DSPlayerModelControlComponent
    constexpr std::size_t kHidden = 0x5A0, kOnlyShadow = 0x2140;        // the reasons as last applied
    const auto entity = reinterpret_cast<Address>(player);
    Address model = 0, table = 0, owner = 0;
    std::uint64_t hidden = 0, only_shadow = 0;
    return entity && ReadMemory(entity + kModelControl, model) && model && ReadMemory(model, table) &&
           table == reinterpret_cast<Address>(GetModuleHandleW(nullptr)) + kModelTable && ReadMemory(model + kEntity, owner) &&
           owner == entity && ReadMemory(model + kHidden, hidden) && ReadMemory(model + kOnlyShadow, only_shadow) &&
           !hidden && !only_shadow;
}

std::optional<OdradekArmState> ReadOdradekArm(const void* arm, const OdradekArmType& type) noexcept {
    std::array<std::byte, kSize> object{};
    if (!IsArm(arm, type) || !ReadMemory(reinterpret_cast<Address>(arm), object)) return {};
    const auto get = [&](std::size_t at, auto& value) { std::memcpy(&value, object.data() + at, sizeof value); };
    OdradekArmState state;
    std::uint8_t at_camera = 0, first_person = 0, bits = 0;
    Address sensor = 0;
    get(kAtCamera, at_camera);
    get(kFirstPerson, first_person);
    get(kState, bits);
    get(kAnimation, state.animation);
    get(kEntity, state.arm);
    get(kSensor, sensor);
    state.at_camera = at_camera != 0;
    state.first_person = first_person != 0;
    state.to_parent = (bits & kToParent) != 0;
    state.turned = (bits & kTurned) != 0;
    if (sensor && !ReadMemory(sensor + kEntity, state.sensor)) state.sensor = nullptr;
    state.aims = (bits & kAims) != 0;
    if (const auto end = state.aims && state.sensor ? ReadEntityFrame(state.sensor) : std::nullopt) {
        std::array<double, 3> target{};
        get(kTarget, target);
        const core::Vec3 to{static_cast<float>(target[0] - end->position[0]), static_cast<float>(target[1] - end->position[1]),
                            static_cast<float>(target[2] - end->position[2])};
        if (const float apart = core::Length(to); apart > 0.1f)
            state.off = std::acos(std::clamp(core::Dot(to, end->forward) / apart, -1.0f, 1.0f)) * 57.29578f;
    }
    return state;
}

}  // namespace decima
