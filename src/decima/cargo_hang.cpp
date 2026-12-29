#include "decima/cargo_hang.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/hand_cargo.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
using Matrix = std::array<std::array<float, 4>, 4>;  // rows: the axes, then the place

// AttachToHelperMover: what it moves, the matrix, the link to the hook, the bound joint, and the link to the piece's handle.
constexpr std::size_t kMoved = 0x48, kLocal = 0x60, kLocalIsIdentity = 0xA0, kHook = 0xD0, kBound = 0x1A0, kBoundJoint = 0x10;
constexpr std::size_t kHandle = 0x280, kSwings = 0x485, kHangSlot = 43;
constexpr std::size_t kEntityMover = 0xC0, kComponents = 0xA0, kComponentList = 0xA8, kOwner = 0x48;
constexpr std::int32_t kMostComponents = 64, kMostLinks = 16;
// DSRealizedBaggageComponent, the helper links of its resource, and the case of the piece's type.
constexpr std::size_t kResource = 0x30, kComponentPiece = 0x58, kLinks = 0x50, kType = 0x38, kCase = 0x49;

// OrientationHelperLink: a joint, or none, and an offset in it.
struct alignas(16) Link {
    JointId joint{};
    Matrix offset{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
};
static_assert(sizeof(Link) == 0x50 && offsetof(Link, offset) == 0x10);

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

std::optional<core::Pose> PoseOf(const Matrix& matrix) noexcept {
    const auto row = [&](std::size_t i) { return core::Vec3{matrix[i][0], matrix[i][1], matrix[i][2]}; };
    const auto x = row(0), y = row(1), z = row(2), at = row(3);
    const auto unit = [](core::Vec3 v) { return std::abs(core::Length(v) - 1) < .002f; };
    if (!unit(x) || !unit(y) || !unit(z) || !(core::Length(core::Cross(x, y) - z) < .004f) || !(core::Length(at) < 5)) return {};
    return core::Pose{core::FromAxes(x, y, z), at};
}

Matrix MatrixOf(const core::Pose& pose) noexcept {
    const auto row = [](core::Vec3 v, float w) { return std::array{v.x, v.y, v.z, w}; };
    const auto axis = [&](core::Vec3 v) { return row(core::Rotate(pose.orientation, v), 0); };
    return {axis({1, 0, 0}), axis({0, 1, 0}), axis({0, 0, 1}), row(pose.position, 1)};
}

// The component of this type that belongs to the entity.
Address Component(Address entity, Address table) noexcept {
    std::int32_t count = 0;
    std::array<Address, kMostComponents> all{};
    const auto list = entity ? Pointer(entity + kComponentList) : 0;
    if (!list || !ReadMemory(entity + kComponents, count) || count <= 0 || count > kMostComponents ||
        !ReadMemory(list, all.data(), static_cast<std::size_t>(count) * sizeof(Address))) return 0;
    for (const auto component : all)
        if (component && Pointer(component) == table && Pointer(component + kOwner) == entity) return component;
    return 0;
}

// Which of the links a hand takes, as 0x11B9220 chooses by the case.
std::int32_t LinkOf(std::uint8_t kind) noexcept { return kind == 8 ? 1 : kind == 10 ? 2 : 0; }

}  // namespace

std::optional<HangTables> ResolveHangTables(const void* hang) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const HangTables tables{base + 0x337CA58, base + 0x327CF28, base + 0x327D068, base + 0x312F898, base + 0x344B558};
    if (!base || !hang || !IsPrimaryTable(tables.mover, base + 0x44826A0, 0x490) ||
        !IsPrimaryTable(tables.component, base + 0x436C5D0, 0x4B0) || !IsPrimaryTable(tables.resource, base + 0x436C940, 0x80) ||
        !IsPrimaryTable(tables.model, base + 0x41F01D0, 0x3E0) || !IsPrimaryTable(tables.skeleton, base + 0x60562D0, 0xA0) ||
        Pointer(tables.mover + kHangSlot * sizeof(Address)) != reinterpret_cast<Address>(hang)) return {};
    return tables;
}

std::uintptr_t PieceEntity(std::uintptr_t piece, std::uint64_t id) noexcept {
    const auto handle = id != kNoPiece && PieceId(piece) == id ? Pointer(piece + 0xF8) : 0;
    return handle > 0x20 ? handle - 0x20 : 0;
}

std::optional<core::Pose> ReadPieceHandle(std::uintptr_t piece, std::uint64_t id, const HangTables& tables) noexcept {
    const auto entity = PieceEntity(piece, id), component = Component(entity, tables.component);
    if (!component || Pointer(component + kComponentPiece) != piece) return {};
    const auto resource = Pointer(component + kResource), type = Pointer(piece + kType);
    std::int32_t links = 0;
    std::uint8_t kind = 0;
    if (!resource || Pointer(resource) != tables.resource || !type || !ReadMemory(type + kCase, kind) ||
        !ReadMemory(resource + kLinks, links) || links <= LinkOf(kind) || links > kMostLinks) return {};
    const auto list = Pointer(resource + kLinks + 8);
    Link link{};
    if (!list || !ReadMemory(list + static_cast<Address>(LinkOf(kind)) * sizeof(Link), link)) return {};
    const auto offset = PoseOf(link.offset), joint = ReadModelJoint(Component(entity, tables.model), tables.skeleton, link.joint);
    return offset && joint ? std::optional(core::Placed(*joint, *offset)) : std::nullopt;
}

std::uintptr_t MovedEntity(const void* mover) noexcept { return Pointer(reinterpret_cast<Address>(mover) + kMoved); }

std::optional<Hung> ReadHung(const void* mover, std::uintptr_t entity, const HangTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(mover);
    Link hook{};
    std::int32_t joint = -1;
    std::uint8_t swings = 0;
    if (!at || !entity || Pointer(at) != tables.mover || Pointer(at + kMoved) != entity || Pointer(entity + kEntityMover) != at) return {};
    const auto bound = Pointer(at + kBound);
    if (!bound || !ReadMemory(bound + kBoundJoint, joint) || joint < 0 || !ReadMemory(at + kHook, hook) ||
        !ReadMemory(at + kSwings, swings)) return {};
    const auto on_joint = PoseOf(hook.offset);
    return on_joint ? std::optional(Hung{joint, *on_joint, swings != 0}) : std::nullopt;
}

// The query that finds the handle in the piece's model is cached behind the link (+0x2D0) and belongs to it. Without a link the
// game does not look at the query, so it stays good for the same link afterwards, and the game's setter 0xF01D30 is not needed.
GamesHang HangAt(void* mover, const core::Pose& local) noexcept {
    static_assert(sizeof(GamesHang::handle) == sizeof(Link) && sizeof(GamesHang::local) == sizeof(Matrix));
    auto* const at = static_cast<std::byte*>(mover);
    GamesHang before;
    std::memcpy(&before.handle, at + kHandle, sizeof before.handle);
    std::memcpy(&before.local, at + kLocal, sizeof before.local);
    std::memcpy(&before.local_is_identity, at + kLocalIsIdentity, 1);
    const Link none{};
    const auto matrix = MatrixOf(local);
    std::memcpy(at + kHandle, &none, sizeof none);
    std::memcpy(at + kLocal, &matrix, sizeof matrix);
    at[kLocalIsIdentity] = std::byte{0};
    return before;
}

void HangAsBefore(void* mover, const GamesHang& before) noexcept {
    auto* const at = static_cast<std::byte*>(mover);
    std::memcpy(at + kHandle, &before.handle, sizeof before.handle);
    std::memcpy(at + kLocal, &before.local, sizeof before.local);
    std::memcpy(at + kLocalIsIdentity, &before.local_is_identity, 1);
}

}  // namespace decima
