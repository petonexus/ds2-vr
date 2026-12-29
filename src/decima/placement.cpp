#include "decima/placement.h"

#include <algorithm>
#include <cmath>

#include "decima/arm_pose.h"
#include "decima/components.h"
#include "decima/gun_select.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr Address kSelectorGlobal = 0xA1DED00, kPreviewUpdate = 0x200C5C0, kRestrictionKey = 0x437CFD0;
constexpr Address kConstructionEntityKey = 0x438FA80;
constexpr Address kConstructionUseCheck = 0x200CF20;
constexpr Address kBehaviour = 0x21C0, kOwner = 0x50;
constexpr Address kOffer = 0x68, kOfferStride = 0x28, kOfferCount = 0x2E8, kSelected = 0x2F0;
constexpr Address kConfigRef = 0x5B0, kPreviewCategory = 0x6F0, kImaginary = 0x6F8;

template <class T>
std::optional<T> Read(Address at) noexcept {
    T value{};
    return ReadMemory(at, value) ? std::optional{value} : std::nullopt;
}

Address Ptr(Address at) noexcept { return Read<Address>(at).value_or(0); }

Address BuilderBehaviour(Gun gun, const GunTables& tables) noexcept {
    if (!gun.weapon || tables.selector <= kSelectorGlobal) return 0;
    const auto module = tables.selector - kSelectorGlobal;
    const auto behaviour = Ptr(gun.weapon + kBehaviour);
    const auto table = Ptr(behaviour);
    return table && Ptr(table + 86 * sizeof(Address)) == module + kPreviewUpdate && Ptr(behaviour + kOwner) == gun.weapon
         ? behaviour : 0;
}

std::optional<Placement::Point> Point(Address at) noexcept {
    const auto value = Read<Placement::Point>(at);
    if (!value || !std::all_of(value->begin(), value->end(), [](double x) { return std::isfinite(x); })) return {};
    return value;
}

std::optional<Placement::ProjectCommand> ReadProjectCommand(Address row) noexcept {
    const auto count = Read<std::int32_t>(row + 0x48);
    const auto commands = Ptr(row + 0x50);
    if (!count || *count <= 0 || *count > 32 || !commands) return {};
    for (int i = 0; i < *count; ++i) {
        const auto entry = Read<std::array<std::uint8_t, 4>>(commands + i * 4);
        if (!entry) return {};
        if (!(*entry)[0]) return Placement::ProjectCommand{(*entry)[1] != 0 && (*entry)[2] != 0, (*entry)[3] != 0};
    }
    return {};
}

std::optional<Placement::Menu> ReadMenu(Address ui) noexcept {
    const auto selector = Ptr(ui + 0x58);
    const auto list = selector ? selector + 0xFA68 : 0;
    const auto head = list ? Read<std::array<std::uint8_t, 5>>(list) : std::nullopt;
    if (!head || (*head)[3] > 12 || ((*head)[3] && (*head)[0] >= (*head)[3])) return {};
    Placement::Menu result{(*head)[0], (*head)[1], (*head)[4], (*head)[3]};
    for (unsigned i = 0; i < result.count; ++i) {
        const auto row = list + 0x10 + 0x58 * i;
        const auto category = Read<std::uint8_t>(row);
        const auto id = Read<std::uint16_t>(row + 2);
        if (!category || *category < 0x13 || *category > 0x1E || !id || !*id || *id == 0x17C) return {};
        result.rows[i] = {*id, *category};
        result.commands[i] = ReadProjectCommand(row);
    }
    if (Read<std::array<std::uint8_t, 5>>(list) != head) return {};
    return result;
}

std::optional<Placement::Input> ReadInput(Address player, const GunTables& tables) noexcept {
    const auto controller = Ptr(player + 0x5658);
    if (!controller || Ptr(controller) != tables.controller) return {};
    constexpr std::array<unsigned, 4> functions{176, 177, 188, 283};
    const auto mask = [&](Address at) -> std::optional<std::uint8_t> {
        const auto action = Read<std::uint32_t>(at + (functions[0] / 32) * 4);
        const auto selector = Read<std::uint32_t>(at + (functions[3] / 32) * 4);
        if (!action || !selector) return {};
        std::uint8_t result = 0;
        for (unsigned i = 0; i < functions.size(); ++i) {
            const auto word = i == 3 ? *selector : *action;
            if (word & (1u << (functions[i] % 32))) result |= static_cast<std::uint8_t>(1u << i);
        }
        return result;
    };
    const auto down = mask(controller + 0x274), pressed = mask(controller + 0x2A4);
    const auto adjustment = [&](Address words) -> std::optional<std::uint8_t> {
        constexpr unsigned first = 203;
        const auto word = Read<std::uint32_t>(words + (first / 32) * 4);
        return word ? std::optional<std::uint8_t>{static_cast<std::uint8_t>((*word >> (first % 32)) & 0x1F)} : std::nullopt;
    };
    const auto adjustment_down = adjustment(controller + 0x274), adjustment_pressed = adjustment(controller + 0x2A4);
    if (!down || !pressed || !adjustment_down || !adjustment_pressed) return {};
    return Placement::Input{*down, *pressed, *adjustment_down, *adjustment_pressed};
}

}  // namespace

bool RegisteredConstructionEntity(const void* entity, const void* construction, const GunTables& tables) noexcept {
    if (!entity || !construction || tables.selector <= kSelectorGlobal) return false;
    const auto key = tables.selector - kSelectorGlobal + kConstructionEntityKey;
    const auto component = MappedComponent(reinterpret_cast<Address>(entity), key);
    return component && Ptr(component + 0x58) == reinterpret_cast<Address>(construction);
}

Address PlacementPreview(Gun gun, const GunTables& tables) noexcept {
    const auto behaviour = BuilderBehaviour(gun, tables);
    return behaviour ? Ptr(behaviour + kImaginary) : 0;
}

Address VisiblePlacementPreview(Gun gun, const GunTables& tables) noexcept {
    const auto behaviour = BuilderBehaviour(gun, tables);
    const auto preview = behaviour ? Ptr(behaviour + kImaginary) : 0;
    if (!preview || !(Read<std::uint64_t>(preview + 0x98).value_or(0) & 2)) return 0;
    const auto reference = Ptr(behaviour + kConfigRef);
    const auto config = reference ? Ptr(reference + 8) : 0;
    const auto category = config ? Read<std::uint8_t>(config + 0x248) : std::nullopt;
    return category && Read<std::uint8_t>(behaviour + kPreviewCategory) == category ? preview : 0;
}

void* NativeProjectCommand(const GunTables& tables, std::uint16_t model) noexcept {
    const auto ui = Ptr(tables.selector);
    const auto menu = ui ? ReadMenu(ui) : std::nullopt;
    if (!menu || (menu->flags & 1)) return nullptr;
    unsigned selected = menu->count;
    for (unsigned i = 0; i < menu->count; ++i) {
        const auto& command = menu->commands[i];
        if (!command || command->pending) return nullptr;
        if (menu->rows[i].id == model && command->selectable) selected = i;
    }
    const auto selector = Ptr(ui + 0x58);
    return selector && selected < menu->count ? reinterpret_cast<void*>(selector + 0xFAC0 + selected * 0x58) : nullptr;
}

std::optional<Placement> ReadPlacement(Address player, const GunTables& tables) noexcept {
    const auto gun = player && tables.selector > kSelectorGlobal ? PlayersGun(player, tables) : std::nullopt;
    const auto kind = gun ? PlacementTool(*gun) : std::nullopt;
    if (!kind) return {};
    const auto module = tables.selector - kSelectorGlobal;
    const auto weapon = gun->weapon, behaviour = BuilderBehaviour(*gun, tables);
    if (!behaviour) return {};
    const auto active = Read<std::uint32_t>(behaviour + kSelected);
    const auto count = Read<std::uint32_t>(behaviour + kOfferCount);
    const auto link = Ptr(behaviour + kConfigRef), config = link ? Ptr(link + 8) : 0;
    const auto category = config ? Read<std::uint8_t>(config + 0x248) : std::nullopt;
    const auto displayed = Read<std::uint8_t>(behaviour + kPreviewCategory);
    const auto pending = Read<std::uint32_t>(behaviour + 0x5BC);
    const auto requesting = config ? Read<std::uint8_t>(config + 0x24C) : std::nullopt;
    Placement result{};
    if (!active || !count || *count > result.offers.size() || *active >= *count ||
        !category || !displayed || !pending || !requesting) return {};
    result.tool = gun->id;
    result.state = gun->state;
    result.category = *category;
    result.preview_category = *displayed;
    result.preview_requested = *requesting != 0;
    result.fire_queue = *pending;
    if (const auto id = Read<std::uint16_t>(behaviour + kOffer + kOfferStride * *active)) result.project = *id;
    if (!result.project || result.project == 0x17C) return {};
    for (unsigned i = 0; i < *count; ++i) {
        const auto row = behaviour + kOffer + kOfferStride * i;
        const auto offered = Read<std::uint8_t>(row + 0x20);
        if (!offered) return {};
        if (!*offered) continue;
        const auto id = Read<std::uint16_t>(row);
        const auto cfg = Ptr(row + 8);
        const auto type = cfg ? Read<std::uint8_t>(cfg + 0x248) : std::nullopt;
        if (!id || !*id || *id == 0x17C || !type) return {};
        result.offers[result.count++] = {*id, *type};
    }
    if (const auto source = Ptr(weapon + 0x338)) result.origin = Point(source + 0xC8);
    if (const auto flags = Read<std::uint32_t>(weapon + 0x2500); flags && (*flags & 1)) result.aim_target = Point(weapon + 0x2508);
    const auto preview = Ptr(behaviour + kImaginary);
    result.preview = preview;
    result.preview_entity = preview != 0;
    if (preview) {
        result.visible = (Read<std::uint64_t>(preview + 0x98).value_or(0) & 2) != 0;
        if (*displayed == *category) {
            result.entity_position = Point(preview + 0xE8);
            if (result.visible) result.position = result.entity_position;
            if (const auto checks = MappedComponent(preview, module + kRestrictionKey)) {
                result.restriction_mask = Read<std::uint32_t>(checks + 0x58);
                const auto table = Ptr(behaviour);
                if (result.restriction_mask && table && Ptr(table + 60 * sizeof(Address)) == module + kConstructionUseCheck)
                    result.checks_weapon_readiness = (*result.restriction_mask & ~2u) != 0;
                result.information = Ptr(checks + 0x60);
                if (const auto marks = Read<std::array<std::uint8_t, Placement::kMarks>>(checks + 0x78)) {
                    result.refused_by.emplace();
                    std::ranges::transform(*marks, result.refused_by->begin(), [](std::uint8_t mark) { return mark != 0; });
                }
                const auto mesh = Ptr(checks);
                if (mesh == module + 0x3291AB8) {
                    if (const auto option = Read<std::uint8_t>(checks + 0x118); option && *option <= 1)
                        result.ladder_variant = option;
                }
                if (mesh == module + 0x3291F90 || mesh == module + 0x3292B98) {
                    if (const auto angle = Read<float>(checks + 0x120); angle && std::isfinite(*angle))
                        result.angle = angle;
                }
            }
        }
    }
    if (*kind == core::Gear::Cqp) {
        if (const auto ui = Ptr(tables.selector)) result.menu = ReadMenu(ui);
    }
    result.input = ReadInput(player, tables);
    const auto after = PlayersGun(player, tables);
    if (!after || after->weapon != weapon || after->id != gun->id || after->state != gun->state ||
        Ptr(weapon + kBehaviour) != behaviour || Ptr(behaviour + kImaginary) != preview ||
        Read<std::uint32_t>(behaviour + kSelected) != active || Read<std::uint8_t>(behaviour + kPreviewCategory) != displayed) return {};
    return result;
}

std::optional<std::array<Placement::Point, 3>> PreviewAxes(const Placement& read) noexcept {
    if (!read.visible || !read.preview || !read.position || read.category != read.preview_category) return {};
    const auto frame = ReadEntityFrame(reinterpret_cast<const void*>(read.preview));
    if (!frame || frame->position != *read.position) return {};
    const auto point = [](core::Vec3 v) { return Placement::Point{v.x, v.y, v.z}; };
    return std::array{point(frame->right), point(frame->forward), point(frame->up)};
}

}  // namespace decima
