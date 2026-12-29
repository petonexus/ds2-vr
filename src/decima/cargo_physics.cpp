#include "decima/cargo_physics.h"

#include <windows.h>
#include <intrin.h>

#include <cmath>
#include <cstring>

#include "core/throw_motion.h"

#include "decima/hand_cargo.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kHeldStill = 0x484;
constexpr std::uint8_t kCart = 8;       // EDSGameBaggageListItem_BaggageCaseType, the only case that 0x11BF3FA holds still
constexpr float kMostHeldStill = 2;     // what it writes

std::optional<core::Vec3> ReadVelocity(Address address) {
    core::Vec3 vector{};
    if (ReadMemory(address, vector) && std::isfinite(core::Length(vector))) return vector;
    return {};
}

// Select the same entry as the native linear-velocity path at 0x11B6090. Do not call the setter.
void ReadBody(Address entity, CargoPhysicsFrame& frame) {
    Address group = 0, entries = 0;
    std::int32_t count = 0;
    if (!ReadMemory(entity + 0xC8, group) || !group ||
        !ReadMemory(group + 0x58, count) || count < 0 || count > 64 ||
        !ReadMemory(group + 0x60, entries) || (count && !entries)) return;
    for (std::int32_t i = 0; i < count; ++i) {
        const auto entry = entries + 0xC0 + 0x140 * i;
        std::uint8_t flags = 0, alternate = 0, blocked = 0;
        std::int32_t filter = 0;
        Address body = 0, linked = 0;
        if (!ReadMemory(entry + 0x78, flags)) return;
        if (!(flags & 4)) continue;
        if (!ReadMemory(entry, body)) return;
        if (!body) continue;
        if (!ReadMemory(body + 0x8C, filter) || !ReadMemory(body + 0x90, alternate)) return;
        if (filter && alternate != 1) continue;
        frame.body = true;
        // Early returns of 0x243CDE0. Passing these fields does not establish what Jolt did.
        if (ReadMemory(body + 0x7B, blocked) && ReadMemory(body + 0x58, linked))
            frame.body_rejects_velocity = blocked != 0 || !linked;
        return;
    }
    frame.body = false;
}

bool FillZeroVector(Address address, core::Vec3 spin) noexcept {
    if (address % 16) return false;
    alignas(16) LONG64 expected[2]{}, desired[2]{};
    static_assert(sizeof spin == 12);
    std::memcpy(desired, &spin, sizeof spin);
    __try {
        return _InterlockedCompareExchange128(reinterpret_cast<volatile LONG64*>(address),
                                              desired[1], desired[0], expected) != 0;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

std::optional<CargoPhysicsFrame> ReadCargoPhysics(const void* component, std::uint64_t id) noexcept {
    const auto part = reinterpret_cast<Address>(component);
    Address piece = 0, entity = 0, handle = 0, carrier = 0;
    if (!part || id == kNoPiece || !ReadMemory(part + 0x58, piece) || PieceId(piece) != id ||
        !ReadMemory(part + 0x48, entity) || !entity || !ReadMemory(piece + 0xF8, handle) ||
        handle < 0x20 || handle - 0x20 != entity || !ReadMemory(piece + 0x98, carrier) || carrier) return {};

    CargoPhysicsFrame frame{};
    if (!ReadMemory(part + 0x128, frame.native_gate) ||
        !ReadMemory(part + kHeldStill, frame.zero_velocity_seconds) || !std::isfinite(frame.zero_velocity_seconds)) return {};
    Address type = 0, release = 0;
    std::uint8_t kind = 0;
    if (ReadMemory(piece + 0x38, type) && type && ReadMemory(type + 0x49, kind)) frame.kind = kind;
    if (ReadMemory(part + 0x218, release)) {
        frame.queued = release != 0;
        if (release) {
            frame.linear = ReadVelocity(release + 0x20);
            frame.angular = ReadVelocity(release + 0x30);
        }
    }
    ReadBody(entity, frame);
    Address current = 0;
    if (!ReadMemory(part + 0x58, current) || current != piece || PieceId(piece) != id ||
        !ReadMemory(piece + 0xF8, current) || current != handle ||
        !ReadMemory(piece + 0x98, carrier) || carrier) return {};
    return frame;
}

std::optional<CargoStrike> ReadCargoStrike(const void* component, std::uint64_t id) noexcept {
    const auto part = reinterpret_cast<Address>(component);
    Address piece = 0, entity = 0;
    std::uint32_t flags = 0;
    CargoStrike strike{};
    if (!part || id == kNoPiece || !ReadMemory(part + 0x58, piece) || PieceId(piece) != id || !ReadMemory(part + 0x48, entity) || !entity ||
        !ReadMemory(entity + 0xE8, strike.at) || !ReadMemory(part + 0x4A8, flags)) return {};
    strike.on = flags >> 11 & 1, strike.hit = flags >> 12 & 1;
    return strike;
}

std::optional<bool> EndCargoHold(void* component, std::uint64_t id) noexcept {
    const auto frame = ReadCargoPhysics(component, id);
    if (!frame || frame->native_gate || !frame->kind) return {};
    if (*frame->kind != kCart) return false;
    if (!(frame->zero_velocity_seconds > 0 && frame->zero_velocity_seconds <= kMostHeldStill)) return {};
    *reinterpret_cast<volatile float*>(reinterpret_cast<Address>(component) + kHeldStill) = 0;
    return true;
}

bool SupplyCargoSpin(void* component, std::uint64_t id, core::Vec3 linear, core::Vec3 spin) noexcept {
    const auto part = reinterpret_cast<Address>(component);
    const float speed = core::Length(linear), turn = core::Length(spin);
    if (!part || !(speed > 0 && speed <= core::CargoFlight::kMostSpeed + .01f && turn > 0 && turn <= core::Swing::kMaxSpin)) return false;
    Address release = 0, current = 0;
    if (!ReadMemory(part + 0x218, release) || !release || release > UINTPTR_MAX - 0x40) return false;
    const auto frame = ReadCargoPhysics(component, id);
    if (!frame || frame->native_gate || frame->zero_velocity_seconds != 0 || frame->body != true ||
        frame->body_rejects_velocity != false || !frame->linear || !frame->angular ||
        core::Length(*frame->angular) != 0) return false;
    const auto impulse = ReadVelocity(release + 0x10);
    const auto pending = ReadVelocity(release + 0x20);
    if (!impulse || core::Length(*impulse) != 0 || !pending ||
        std::memcmp(&linear, &*frame->linear, sizeof linear) || std::memcmp(&linear, &*pending, sizeof linear) ||
        !ReadMemory(part + 0x218, current) || current != release) return false;
    return FillZeroVector(release + 0x30, spin);
}

}  // namespace decima
