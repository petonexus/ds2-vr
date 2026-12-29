#include "decima/care_pod.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
using Matrix = std::array<std::array<float, 4>, 4>;  // rows: the axes, then the place

constexpr std::size_t kPlayerEquipment = 0x5718;
// 0xF69970 makes an entity for each piece of equipment and keeps a handle to it here, 0x20 bytes apart. The pod is the third.
constexpr std::size_t kPodHandle = 0x58 + 2 * 0x20, kInEntity = 0x20, kPodComponent = 0xBB8, kOwner = 0x48;
constexpr std::size_t kEntityMover = 0xC0, kNextParent = 0x350;
// AttachToHelperMover: what it moves, the matrix, whether that is none, the link to the hook and the joint that was found for it.
constexpr std::size_t kMoved = 0x48, kLocal = 0x60, kPlain = 0xA0, kHookOffset = 0xE0, kBound = 0x1A0, kBoundJoint = 0x10;
constexpr unsigned kMoverSize = 0x280, kCustomSize = 0x490, kAttachedSize = 0x3D0;

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}

std::optional<core::Pose> PoseOf(const Matrix& matrix) noexcept {
    const auto row = [&](std::size_t i) { return core::Vec3{matrix[i][0], matrix[i][1], matrix[i][2]}; };
    const auto x = row(0), y = row(1), z = row(2), at = row(3);
    const auto unit = [](core::Vec3 v) { return std::abs(core::Length(v) - 1) < .002f; };
    if (!unit(x) || !unit(y) || !unit(z) || !(core::Length(core::Cross(x, y) - z) < .004f) || !(core::Length(at) < 5)) return {};
    return core::Pose{core::FromAxes(x, y, z), at};
}

}  // namespace

std::optional<PodHang> ReadPodHang(Address player, const CareTables& tables, const char** why) noexcept {
    const auto no = [&](const char* reason) { if (why) *why = reason; return std::nullopt; };
    const auto equipment = Pointer(player ? player + kPlayerEquipment : 0);
    if (!equipment || Pointer(equipment) != tables.equipment) return no("no equipment");
    const auto handle = Pointer(equipment + kPodHandle), component = Pointer(equipment + kPodComponent);
    PodHang hang;
    hang.entity = handle > kInEntity ? handle - kInEntity : 0;
    if (!hang.entity || !component || Pointer(component + kOwner) != hang.entity) return no("no pod");
    hang.mover = Pointer(hang.entity + kEntityMover);
    const auto type = Pointer(hang.mover);
    if (!type || (!IsPrimaryTable(type, tables.mover, kMoverSize) && !IsPrimaryTable(type, tables.custom_mover, kCustomSize)))
        return no("another mover has the pod");
    if (Pointer(hang.mover + kMoved) != hang.entity) return no("the mover moves something else");
    // An Entity itself ends at 0x330. Only this type of it has the field: past any other lies the memory of something else.
    if (IsPrimaryTable(Pointer(hang.entity), tables.attached, kAttachedSize) && Pointer(hang.entity + kNextParent))
        return no("the pod changes its parent");
    const auto bound = Pointer(hang.mover + kBound);
    if (!bound || !ReadMemory(bound + kBoundJoint, hang.joint) || hang.joint < 0) return no("the mover has no joint");
    Matrix hook{}, local{};
    std::uint8_t plain = 0;
    if (!ReadMemory(hang.mover + kHookOffset, hook) || !ReadMemory(hang.mover + kLocal, local) || !ReadMemory(hang.mover + kPlain, plain))
        return no("the mover could not be read");
    const auto on_joint = PoseOf(hook), on_hook = PoseOf(local);
    if (!on_joint || !on_hook) return no("the mover's matrices are no poses");
    hang.hook = *on_joint, hang.local = *on_hook, hang.plain = plain != 0;
    return hang;
}

void HangPod(const PodHang& hang, const core::Pose& local, bool plain) noexcept {
    const auto axis = [&](core::Vec3 v) { v = core::Rotate(local.orientation, v); return std::array{v.x, v.y, v.z, 0.f}; };
    const Matrix matrix{axis({1, 0, 0}), axis({0, 1, 0}), axis({0, 0, 1}), std::array{local.position.x, local.position.y, local.position.z, 1.f}};
    if (!hang.mover || !std::isfinite(core::Length(local.position)) || !std::isfinite(matrix[0][0] + matrix[1][1] + matrix[2][2])) return;
    auto* const at = reinterpret_cast<std::byte*>(hang.mover);
    std::memcpy(at + kLocal, &matrix, sizeof matrix);
    at[kPlain] = std::byte{plain};
}

std::optional<PodHang> PodLoan::Read(Address player, const CareTables& tables, const char** why) noexcept {
    const auto hang = ReadPodHang(player, tables, why);
    if (!hang) return {};
    const auto same = [&] {
        const auto &p = hang->local.orientation, &q = own_->orientation;
        return core::Length(hang->local.position - own_->position) < 1e-4f && std::abs(p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w) > .99999f;
    };
    if (!own_ || player != player_ || hang->mover != mover_ || !same()) {
        game_ = hang->local, plain_ = hang->plain;
        own_.reset();
    }
    player_ = player;
    return hang;
}

void PodLoan::Put(const PodHang& hang, const core::Pose& local) noexcept {
    HangPod(hang, local, false);
    own_ = local, mover_ = hang.mover;
}

void PodLoan::Return(const PodHang& hang) noexcept {
    if (own_ && game_ && hang.mover == mover_) HangPod(hang, *game_, plain_);
    own_.reset();
}

void PodLoan::Settle(Address player, const CareTables& tables) noexcept {
    if (!left_) return;
    if (player == player_)
        if (const auto hang = Read(player, tables)) Return(*hang);
    *this = {};
}

}  // namespace decima
