#include "decima/grenade_spawn.h"

#include <windows.h>

#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/arm_pose.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr Address kCreator = 0x1FF17D0, kCall = 0x201F509, kReturn = kCall + 5, kTextEnd = 0x2C15E33;
constexpr Address kHandGrenadeThrow = 0x201F260, kThrowUpdate = 0x1133090, kGate = 0x1FF42B0;
constexpr Address kBoomerangThrowSlot = 0x2009B40, kBoomerangGate = 0x200A4F0;
constexpr std::size_t kStateController = 0xA0, kStatePlugin = 0x190, kPhase = 0x1B4, kGateSlot = 60;
constexpr std::size_t kController = 0x5658, kMarks = 0x7370;  // what the animation passed in this update, a bit each
constexpr std::uint64_t kLetGo = std::uint64_t{1} << 46;
constexpr Address kLimits = 0xFA1C50, kRefusalReturn = 0xFAA256;
constexpr std::size_t kShooter = 0x20, kWeapon = 0x28, kStart = 0x30, kVelocity = 0x70;
constexpr std::size_t kBehavior = 0x21C0;
constexpr std::size_t kAim = 0x2500, kAimVelocity = 0xF0;
constexpr long kHasAimVelocity = 1 << 7;
constexpr std::size_t kAimPlace = 0xB0, kEntityPlace = 0xE8;  // both a WorldTransform: three doubles, then the turn
constexpr long kHasAimPlace = 1 << 6;

Address Behavior(const Gun& gun, Address throws) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    Address behavior = 0, owner = 0, table = 0, method = 0;
    if (!base || !gun.weapon || !ReadMemory(gun.weapon + kBehavior, behavior) || !behavior ||
        !ReadMemory(behavior + 0x50, owner) || owner != gun.weapon || !ReadMemory(behavior, table) || !table ||
        !ReadMemory(table + 46 * sizeof(Address), method) || method != base + throws) return 0;
    return behavior;
}

Address GrenadeBehavior(const Gun& gun) noexcept {
    return GripOf(gun) == WeaponGrip::Grenade ? Behavior(gun, kHandGrenadeThrow) : 0;
}

// Of either weapon that leaves by the same way: the request at +0x5BC, the state that throws, the gate in slot 60, the place and the
// velocity of the aim block, and one creation. READ for the boomerang in 0x2009B40, 0x2009EB0, 0x2026050 and 0x200A4F0.
Address ThrownBehavior(const Gun& gun) noexcept {
    return GripOf(gun) == WeaponGrip::Boomerang ? Behavior(gun, kBoomerangThrowSlot) : GrenadeBehavior(gun);
}

}  // namespace

bool ThrownByHand(WeaponGrip grip) noexcept { return grip == WeaponGrip::Grenade || grip == WeaponGrip::Boomerang; }

bool GrenadePreviewSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + 0xE7F9D0;
}

bool OwnsPreview(const void* reticle, const Gun& gun) noexcept {
    Address weapon_handle = 0;
    return reticle && gun.weapon &&
           ReadMemory(reinterpret_cast<Address>(reticle) + 0x20, weapon_handle) && weapon_handle == gun.weapon + 0x20;
}

bool GrenadeOwnsPreview(const void* reticle, const Gun& gun) noexcept {
    return GripOf(gun) == WeaponGrip::Grenade && OwnsPreview(reticle, gun);
}

bool PreviewDraws(const void* reticle) noexcept {
    Address source = 0;
    std::int32_t state = 0;
    return reticle && ReadMemory(reinterpret_cast<Address>(reticle) + 0x10, source) && source &&
           ReadMemory(source + 0x14, state) && state >= 4 && state <= 6;
}

bool GrenadeVelocitySite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + 0x1FF96A0;
}

bool GrenadeOwnsBehavior(const void* behavior, const Gun& gun) noexcept {
    return behavior && reinterpret_cast<Address>(behavior) == ThrownBehavior(gun);
}

std::optional<GrenadeVelocityOverride> TakeGrenadeVelocity(const void* behavior, const Gun& gun,
                                                            core::Vec3 world, const std::optional<std::array<double, 3>>& start) noexcept {
    const auto speed = core::Length(world);
    if (!(speed > 0 && std::isfinite(speed)) || !GrenadeOwnsBehavior(behavior, gun)) return {};
    GrenadeVelocityOverride previous{gun.weapon + kAim, {}, false, {}};
    long word = 0;
    if (!ReadMemory(previous.aim, word) || !ReadMemory(previous.aim + kAimVelocity, previous.previous) ||
        !GrenadeOwnsBehavior(behavior, gun)) return {};
    previous.was_set = (word & kHasAimVelocity) != 0;
    const std::array velocity{world.x, world.y, world.z, 0.f};
    std::memcpy(reinterpret_cast<void*>(previous.aim + kAimVelocity), velocity.data(), sizeof velocity);
    InterlockedOr(reinterpret_cast<volatile long*>(previous.aim), kHasAimVelocity);
    std::array<std::byte, 0x40> place{}, before{};
    if (start && std::isfinite((*start)[0]) && std::isfinite((*start)[1]) && std::isfinite((*start)[2]) &&
        ReadWorldFrame(gun.weapon + kEntityPlace) && ReadMemory(gun.weapon + kEntityPlace, place) && ReadMemory(previous.aim + kAimPlace, before)) {
        std::memcpy(place.data(), start->data(), sizeof *start);
        previous.place = before;
        previous.place_was_set = (word & kHasAimPlace) != 0;
        std::memcpy(reinterpret_cast<void*>(previous.aim + kAimPlace), place.data(), sizeof place);
        InterlockedOr(reinterpret_cast<volatile long*>(previous.aim), kHasAimPlace);
    }
    return previous;
}

void GiveBackGrenadeVelocity(const GrenadeVelocityOverride& previous) noexcept {
    std::memcpy(reinterpret_cast<void*>(previous.aim + kAimVelocity), previous.previous.data(), sizeof previous.previous);
    auto* word = reinterpret_cast<volatile long*>(previous.aim);
    if (previous.was_set) InterlockedOr(word, kHasAimVelocity);
    else InterlockedAnd(word, ~kHasAimVelocity);
    if (!previous.place) return;
    std::memcpy(reinterpret_cast<void*>(previous.aim + kAimPlace), previous.place->data(), sizeof *previous.place);
    if (previous.place_was_set) InterlockedOr(word, kHasAimPlace);
    else InterlockedAnd(word, ~kHasAimPlace);
}

bool NativeFireIntentSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + 0xFA6FB0;
}

bool GrenadeThrowSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + kHandGrenadeThrow;
}

bool BoomerangThrowSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + kBoomerangThrowSlot;
}

std::optional<BoomerangFlight> ReadBoomerangFlight(const Gun& gun) noexcept {
    constexpr std::size_t kFlying = 0x7F4;  // then the byte that stands in the one update of the return
    const auto behavior = GripOf(gun) == WeaponGrip::Boomerang ? ThrownBehavior(gun) : 0;
    std::array<std::uint8_t, 2> says{};
    if (!behavior || !ReadMemory(behavior + kFlying, says) || says[0] > 1 || says[1] > 1 || ThrownBehavior(gun) != behavior) return {};
    return BoomerangFlight{says[0] != 0, says[1] != 0};
}

bool ThrowStateSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + kThrowUpdate;
}

bool ThrowWaits(const void* state, Address player, const Gun& gun, const GunTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(state);
    Address plugin = 0, controller = 0, own = 0;
    std::uint32_t phase = 0;
    std::uint64_t marks = 0;
    return at && player && ThrownBehavior(gun) && ReadMemory(at + kPhase, phase) && !phase &&
           ReadMemory(at + kStatePlugin, plugin) && PlayersAttack(reinterpret_cast<const void*>(plugin), player, tables) &&
           ReadMemory(at + kStateController, controller) && controller && ReadMemory(player + kController, own) && own == controller &&
           ReadMemory(controller + kMarks, marks) && !(marks & kLetGo);
}

bool GrenadeMayGo(const Gun& gun) noexcept {
    const auto behavior = ThrownBehavior(gun);
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto own = base + (GripOf(gun) == WeaponGrip::Boomerang ? kBoomerangGate : kGate);
    Address table = 0, gate = 0;
    return behavior && ReadMemory(behavior, table) && ReadMemory(table + kGateSlot * sizeof(Address), gate) && gate == own &&
           reinterpret_cast<int (*)(Address)>(gate)(behavior) == 0;
}

PassedMark::PassedMark(const void* state) noexcept {
    Address controller = 0;
    std::uint64_t marks = 0;
    if (!ReadMemory(reinterpret_cast<Address>(state) + kStateController, controller) || !controller ||
        !ReadMemory(controller + kMarks, marks) || (marks & kLetGo)) return;
    marks_ = controller + kMarks;
    *reinterpret_cast<std::uint64_t*>(marks_) |= kLetGo;
}

PassedMark::~PassedMark() {
    if (marks_) *reinterpret_cast<std::uint64_t*>(marks_) &= ~kLetGo;
}

std::optional<std::uint32_t> ReadGrenadeThrowRequest(const void* behavior, const Gun& gun) noexcept {
    const auto address = reinterpret_cast<Address>(behavior);
    std::uint32_t pending = 0;
    if (!address || ThrownBehavior(gun) != address || !ReadMemory(address + 0x5BC, pending)) return {};
    return pending;
}

bool GrenadeCreateSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    std::array<std::uint8_t, 5> bytes{};
    if (!base || reinterpret_cast<Address>(match) != base + kCreator || !ReadMemory(base + kCall, bytes) || bytes[0] != 0xE8)
        return false;
    std::int32_t relative = 0;
    std::memcpy(&relative, bytes.data() + 1, sizeof relative);
    return kReturn + static_cast<Address>(relative) == kCreator;
}

// The first frame of the game itself, past those of the hook.
static bool CalledFrom(Address from, Address base, std::span<void* const> stack) noexcept {
    if (!base) return false;
    for (const auto* frame : stack) {
        const auto address = reinterpret_cast<Address>(frame);
        if (address >= base + 0x1000 && address < base + kTextEnd) return address == base + from;
    }
    return false;
}

bool GrenadeCreateCaller(Address base, std::span<void* const> stack) noexcept { return CalledFrom(kReturn, base, stack); }
bool AimRefusalCaller(Address base, std::span<void* const> stack) noexcept { return CalledFrom(kRefusalReturn, base, stack); }

bool AimRefusalCaller() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    void* stack[24]{};
    return AimRefusalCaller(base, {stack, CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr)});
}

bool AimLimitsSite(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + kLimits;
}

std::optional<core::AimFromBody> ReadAimFromBody(const void* attack, const Gun& gun) noexcept {
    constexpr std::size_t kHandle = 0x148, kAngles = 0x1B0, kOutside = 0x24CB;
    const auto address = reinterpret_cast<Address>(attack);
    Address handle = 0;
    std::array<float, 2> angles{};
    std::uint8_t outside = 0;
    if (!address || !gun.weapon || !ReadMemory(address + kHandle, handle) || handle != gun.weapon + 0x20 ||
        !ReadMemory(address + kAngles, angles) || !ReadMemory(gun.weapon + kOutside, outside) || outside > 1 ||
        !(std::abs(angles[0]) <= 180) || !(std::abs(angles[1]) <= 180)) return {};
    return core::AimFromBody{angles[0], angles[1], outside != 0};
}

bool GrenadeCreateCaller() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    void* stack[24]{};
    return GrenadeCreateCaller(base, {stack, CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr)});
}

std::optional<GrenadeStock> ReadGrenadeStock(const Gun& gun) noexcept {
    const auto behavior = GrenadeBehavior(gun);
    GrenadeStock result{};
    if (!behavior || !ReadMemory(behavior + 0x624, result) || result.loaded > INT32_MAX || result.reserve > INT32_MAX ||
        GrenadeBehavior(gun) != behavior) return {};
    return result;
}

std::optional<GrenadeStock> ReadStoredGrenadeStock(const Gun& gun) noexcept {
    const auto behavior = GrenadeBehavior(gun);
    constexpr std::size_t kMode = 0x2F0, kFirst = 0x68, kStride = 0x28, kTag = 2;
    // The native fixed reserve table ends at its count field. Do not follow its -1 fallback on a missing tag.
    struct Reserve {
        std::uint8_t tag;
        std::byte padding[3];
        std::uint32_t amount;
    };
    static_assert(sizeof(Reserve) == 8);
    constexpr std::size_t kReserveCount = 0x200;
    std::array<Reserve, kReserveCount / sizeof(Reserve)> entries{};
    Address table = 0, current = 0;
    std::int32_t mode = 0, count = 0, verified = 0;
    std::uint8_t tag = 0;
    std::uint32_t loaded = 0;
    if (!behavior || !ReadMemory(behavior + kMode, mode) || mode < 0 ||
        static_cast<std::size_t>(mode) >= (kMode - kFirst) / kStride ||
        !ReadMemory(behavior + kFirst + kStride * mode + kTag, tag) ||
        !ReadMemory(behavior + 0x2F8, loaded) || loaded > INT32_MAX ||
        !ReadMemory(behavior + 0x300, table) || !table || !ReadMemory(table + kReserveCount, count) ||
        count <= 0 || count > static_cast<int>(entries.size()) ||
        !ReadMemory(table, entries.data(), sizeof(Reserve) * static_cast<std::size_t>(count))) return {};
    std::optional<std::uint32_t> reserve;
    for (int i = 0; i < count; ++i) {
        if (entries[i].tag != tag) continue;
        if (reserve || entries[i].amount > INT32_MAX) return {};
        reserve = entries[i].amount;
    }
    if (!reserve || !ReadMemory(behavior + kMode, verified) || verified != mode ||
        !ReadMemory(behavior + 0x300, current) || current != table || GrenadeBehavior(gun) != behavior) return {};
    return GrenadeStock{loaded, *reserve};
}

bool GrenadesGone(const Gun& gun) noexcept {
    constexpr GrenadeStock kNone{};
    return ReadGrenadeStock(gun) == kNone && ReadStoredGrenadeStock(gun) == kNone;
}

std::optional<GrenadeLaunch> ReadGrenadeLaunch(const void* block, Address player, const Gun& gun) noexcept {
    const auto at = reinterpret_cast<Address>(block);
    Address shooter = 0, weapon = 0;
    GrenadeLaunch launch{gun.id, {}, {}};
    if (!at || !player || !gun.weapon || !gun.id || !ThrownByHand(GripOf(gun)) ||
        !ReadMemory(at + kShooter, shooter) || shooter != player || !ReadMemory(at + kWeapon, weapon) || weapon != gun.weapon ||
        !ReadMemory(at + kStart, launch.start) || !ReadMemory(at + kVelocity, launch.velocity)) return {};
    for (const auto x : launch.start) if (!std::isfinite(x)) return {};
    for (const auto x : launch.velocity) if (!std::isfinite(x)) return {};
    return launch;
}

}  // namespace decima
