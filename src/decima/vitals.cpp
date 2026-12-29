#include "decima/vitals.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstring>

#include "decima/hand_state.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kParameters = 0x56C8, kController = 0x5658, kAction = 0x7548, kLife = 0x2D0;
constexpr std::size_t kLifeOwner = 0xA0, kLifeController = 0xA8, kLifeParameters = 0xB0;
constexpr std::size_t kBlood = 0xD8, kBloodMax = 0xDC, kStamina = 0x13C, kCeiling = 0x134, kTotal = 0x130;
constexpr std::size_t kBreath = 0x16C, kLungs = 0x170;
constexpr std::size_t kPlayerLife = 0x56E8, kAimController = 0x158, kAimInfo = 0x28, kStaminaState = 0x9D;
using Snapshot = std::array<std::byte, kLungs + sizeof(float)>;

Address Pointer(Address base, std::size_t offset = 0) noexcept {
    Address pointer{};
    return base && base <= UINTPTR_MAX - offset && ReadMemory(base + offset, pointer) ? pointer : 0;
}

template <typename T>
T Field(const Snapshot& snapshot, std::size_t offset) noexcept {
    T result{};
    std::memcpy(&result, snapshot.data() + offset, sizeof result);
    return result;
}

std::optional<Gauge> Read(const Snapshot& snapshot, std::size_t at, std::size_t maximum) {
    const auto value = Field<float>(snapshot, at), full = Field<float>(snapshot, maximum);
    if (!std::isnormal(full) || full <= 0 || !(value >= 0 && value <= full)) return {};
    return Gauge{value, full};
}

core::StaminaState Condition(Address player, Address life, const VitalTables& tables) noexcept {
    using State = core::StaminaState;
    if (!tables.hud_slot || !tables.aim_controller || !tables.aim_info || Pointer(player, kPlayerLife) != life)
        return State::Unknown;
    const auto manager = Pointer(tables.hud_slot), hud = Pointer(manager, kAimController);
    std::uint8_t icon = 0;
    if (!hud || hud > UINTPTR_MAX - kStaminaState || Pointer(hud) != tables.aim_controller ||
        Pointer(hud, kAimInfo) != tables.aim_info || !ReadMemory(hud + kStaminaState, icon) ||
        Pointer(manager, kAimController) != hud || Pointer(tables.hud_slot) != manager) return State::Unknown;
    // The game's own chosen icon already considers equipment, water, activity and exceptions.
    switch (icon) {
        case 0: return State::Normal;
        case 1: return State::Water;
        case 2: return State::Cold;
        case 3: return State::Heat;
        default: return State::Unknown;
    }
}

}  // namespace

std::optional<VitalTables> ResolveVitalTables() noexcept {
    const auto hands = ResolveHandTables();
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto life = base + 0x3245E20;
    if (!hands || !IsPrimaryTable(life, base + 0x4351C90, 0x670)) return {};
    return VitalTables{hands->parameters, hands->controller, life, base + 0xA1DED00, base + 0x32DA370, base + 0x32DDD48};
}

std::optional<LifeGauges> ReadVitals(std::uintptr_t player, const VitalTables& tables) noexcept {
    const auto params = Pointer(player, kParameters), controller = Pointer(player, kController);
    if (!params || !controller || !tables.parameters || !tables.controller || !tables.life ||
        Pointer(params) != tables.parameters || Pointer(controller) != tables.controller) return {};
    const auto life = Pointer(params, kLife);
    std::int32_t action{};
    Snapshot sample;
    if (!ReadMemory(life, sample) || Field<Address>(sample, 0) != tables.life || Field<Address>(sample, kLifeOwner) != player ||
        Field<Address>(sample, kLifeParameters) != params || Field<Address>(sample, kLifeController) != controller ||
        controller > UINTPTR_MAX - kAction || !ReadMemory(controller + kAction, action) || (action != 1 && action != 8 && action != 14) ||
        Pointer(params, kLife) != life || Pointer(player, kParameters) != params || Pointer(player, kController) != controller) return {};
    // The stamina gauge uses total capacity. Its lowered ceiling is a distinct value, not the amount remaining.
    LifeGauges gauges{Read(sample, kBlood, kBloodMax), Read(sample, kStamina, kTotal), Read(sample, kBreath, kLungs), {}};
    gauges.condition = Condition(player, life, tables);
    if (!gauges.blood && !gauges.stamina && !gauges.breath && gauges.condition == core::StaminaState::Unknown) return {};
    if (const auto cap = Read(sample, kCeiling, kTotal); gauges.stamina && cap && cap->value >= gauges.stamina->value)
        gauges.stamina_ceiling = cap->value;
    return gauges;
}

core::Vitals LifeGauges::Levels() const {
    const auto percent = [](const std::optional<Gauge>& gauge) {
        return gauge ? static_cast<std::uint8_t>(std::lround((gauge->value / gauge->maximum) * 100)) : core::Vitals::kMissing;
    };
    core::Vitals levels{percent(blood), percent(stamina), percent(breath)};
    levels.condition = condition;
    if (stamina && stamina_ceiling) levels.ceiling = percent(Gauge{*stamina_ceiling, stamina->maximum});
    return levels;
}

}  // namespace decima
