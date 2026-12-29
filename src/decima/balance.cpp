#include "decima/balance.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kParameters = 0x56C8;  // of the player's entity, as in hand_state.cpp
constexpr Address kParametersTable = 0x3245590;
constexpr std::size_t kFlags = 0x5D0, kObject = 0x12A0;  // of the parameters: the action flags, and a pointer to the lean's object
constexpr std::size_t kLoad = 0x1340, kLoadSkips = 0xE1;  // of the parameters: the cargo's load numbers, and their byte that skips
constexpr std::size_t kController = 0x5658, kLock = 0x7388, kLockToo = 0x7390;  // of the entity: its controller, and its locks

// The lean's object, 0x280 bytes, taken in one read so that its numbers are of the same moment.
constexpr std::size_t kSize = 0x280;
constexpr std::size_t kActive = 0, kIntensity = 0xC, kLean = 0x48, kRaw = 0x4C, kGain = 0x244, kPush = 0x260;

// Numbers of EDSPlayerActionFlagExported, one bit each, from dword 0.
constexpr std::size_t kSubjectCamera = 2, kRightStrap = 132, kLeftStrap = 133, kRightHeld = 134, kLeftHeld = 135, kUnstable = 257;
constexpr std::size_t kFlagWords = kUnstable / 32 + 1;

template <class Value>
Value From(const std::array<std::byte, kSize>& object, std::size_t at) noexcept {
    Value value;
    std::memcpy(&value, object.data() + at, sizeof value);
    return value;
}

// The lean's object of this entity, if its parameters are what they should be.
bool FindObject(const void* player_entity, Address& parameters, Address& object) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    Address table = 0;
    return base && ReadMemory(reinterpret_cast<Address>(player_entity) + kParameters, parameters) && ReadMemory(parameters, table) &&
           table == base + kParametersTable && ReadMemory(parameters + kObject, object);
}

}  // namespace

std::optional<BalanceState> ReadBalance(const void* player_entity) noexcept {
    Address parameters = 0, at = 0;
    std::array<std::uint32_t, kFlagWords> flags{};
    std::array<std::byte, kSize> object{};
    if (!FindObject(player_entity, parameters, at) || !ReadMemory(parameters + kFlags, flags) || !ReadMemory(at, object)) return {};
    const auto flag = [&](std::size_t number) { return (flags[number / 32] >> (number % 32) & 1) != 0; };
    BalanceState state{From<std::uint8_t>(object, kActive) != 0, From<float>(object, kLean), From<float>(object, kRaw),
                       From<float>(object, kPush), From<float>(object, kGain), flag(kUnstable), flag(kRightStrap),
                       flag(kLeftStrap), flag(kRightHeld), flag(kLeftHeld), flag(kSubjectCamera)};
    state.intensity = From<float>(object, kIntensity);
    Address load = 0, controller = 0;
    std::uint8_t skips = 0;
    std::uint64_t lock = 0, lock_too = 0;
    state.load_skips = ReadMemory(parameters + kLoad, load) && load && ReadMemory(load + kLoadSkips, skips) && skips != 0;
    state.locked = ReadMemory(reinterpret_cast<Address>(player_entity) + kController, controller) && controller &&
                   ReadMemory(controller + kLock, lock) && ReadMemory(controller + kLockToo, lock_too) && ((lock | lock_too) >> 32 & 1) != 0;
    if (!std::isfinite(state.lean) || !std::isfinite(state.raw) || !std::isfinite(state.push) || !std::isfinite(state.gain) ||
        !std::isfinite(state.intensity)) return {};
    return state;
}

LeanAside::LeanAside(const void* player_entity) noexcept {
    Address parameters = 0, object = 0;
    float lean = 0;
    if (!player_entity || !FindObject(player_entity, parameters, object) || !object || !ReadMemory(object + kLean, lean) ||
        !std::isfinite(lean)) return;
    was_ = lean;
    if (std::abs(lean) < kRefuses) return;
    lean_ = reinterpret_cast<float*>(object + kLean);
    *lean_ = shown_ = std::copysign(kStands, lean);
}

LeanAside::~LeanAside() {
    if (lean_ && *lean_ == shown_) *lean_ = was_;  // the game may have worked it out anew meanwhile
}

}  // namespace decima
