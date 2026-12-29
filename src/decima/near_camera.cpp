#include "decima/near_camera.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uintptr_t kTest = 0x1CC4460;
// DSNpcGroundMover, DSNpcSimpleMover, DSNpcAirMover, DSNpcAttachMover, DSNpcAttachEntityMover, DSNpcRideFloaterMover and
// DSNpcRideVehicleMover: every type of DSNpcMoverBase.
constexpr std::array<std::uintptr_t, 7> kMovers{0x337D010, 0x3387A00, 0x337DFF0, 0x337CDC8, 0x337C3B8, 0x33881C8, 0x3387ED0};
// Primary tables of DSVehicleTruck and DSVehicleMotorbike. These identify the entity, not its mover.
constexpr std::array<std::uintptr_t, 2> kVehicles{0x33AF800, 0x33AB6B8};
constexpr std::uintptr_t kEntity = 0x48;  // of the component
constexpr std::uintptr_t kMover = 0xC0;   // Entity.Mover
constexpr std::uintptr_t kMeshAlphaMessage = 0x3382030;  // the table of MsgDSModifyMeshAlpha

}  // namespace

PeoplesMovers PeoplesMoversAt(const void* signature_match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    PeoplesMovers movers;
    if (base && reinterpret_cast<std::uintptr_t>(signature_match) == base + kTest) {
        const auto at = [base](std::uintptr_t table) { return base + table; };
        std::ranges::transform(kMovers, movers.tables.begin(), at);
        std::ranges::transform(kVehicles, movers.vehicles.begin(), at);
    }
    return movers;
}

const void* PersonOf(const void* component, const PeoplesMovers& movers) noexcept {
    std::uintptr_t entity = 0, mover = 0, table = 0;
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(component) + kEntity, entity) || !ReadMemory(entity + kMover, mover) ||
        !ReadMemory(mover, table) || !table) return nullptr;
    return std::ranges::find(movers.tables, table) != movers.tables.end() ? reinterpret_cast<const void*>(entity) : nullptr;
}

bool IsApplyModelVisibility(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0xEC44D0;
}

bool ApplyShownBody(void* component, const void* player, ModelVisibilityCall* apply, void* context) {
    constexpr std::uintptr_t kModelControl = 0x5720, kModelTable = 0x324B8D8, kShadow = 0x2138;
    constexpr LONG64 kFirstPersonShadowOnly = 0x800;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto entity = reinterpret_cast<std::uintptr_t>(player);
    const auto model = reinterpret_cast<std::uintptr_t>(component);
    std::uintptr_t owned = 0, table = 0, owner = 0;
    LONG64 requested = 0;
    if (!base || !entity || !model || !ReadMemory(entity + kModelControl, owned) || owned != model ||
        !ReadMemory(model, table) || table != base + kModelTable || !ReadMemory(model + kEntity, owner) || owner != entity ||
        !ReadMemory(model + kShadow, requested) || !(requested & kFirstPersonShadowOnly)) {
        apply(component, context);
        return false;
    }
    auto* shadow = reinterpret_cast<volatile LONG64*>(model + kShadow);
    const auto previous = InterlockedAnd64(shadow, ~kFirstPersonShadowOnly);
    // The resolver owns its applied cache. Restore only our bit, even if the resolver is interrupted or another reason changes.
    __try {
        apply(component, context);
    } __finally {
        if (previous & kFirstPersonShadowOnly) InterlockedOr64(shadow, kFirstPersonShadowOnly);
    }
    return true;
}

bool VehicleAtCamera(const void* component, const PeoplesMovers& movers, VehicleFade* observation) noexcept {
    if (observation) *observation = {};
    std::uintptr_t entity = 0, table = 0;
    if (!component || !ReadMemory(reinterpret_cast<std::uintptr_t>(component) + kEntity, entity) || !entity ||
        !ReadMemory(entity, table) || !table) return false;
    if (std::ranges::find(movers.vehicles, table) == movers.vehicles.end()) return false;
    if (observation) {
        // The vehicle answers the mesh alpha message with its own value after the camera test.
        // Sample the input only. Other components and the final drawing can still change the result.
        observation->bike = table == movers.vehicles[1];
        float alpha = 0;
        if (ReadMemory(entity + 0x560, alpha) && alpha >= 0 && alpha <= 1)
            observation->opacity = alpha == 0 ? VehicleFade::Invisible : alpha == 1 ? VehicleFade::Opaque : VehicleFade::Partial;
    }
    return true;
}

std::optional<DrivenSample> DrivenVehicle(const void* state, const void* player, const PeoplesMovers& movers) noexcept {
    // The Drive state names both its controller and its plugin. The embedded player driver and vehicle name each other.
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t controller = 0, owner = 0, plugin = 0, table = 0, vehicle = 0, bound = 0;
    std::uint32_t action = 0, kind = 0;
    float opacity = 0;
    const auto at = reinterpret_cast<std::uintptr_t>(state);
    if (!base || !at || !player || !movers.vehicles[0] ||
        !ReadMemory(at + 0xA0, controller) || !controller ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(player) + 0x5658, owner) || controller != owner ||
        !ReadMemory(controller + 0x7548, action) || action != 14 || !ReadMemory(at + 0x190, plugin) || !plugin) return {};
    const auto driver = plugin + 0x2A8;
    if (!ReadMemory(driver, table) || table != base + 0x325E2A0 ||
        !ReadMemory(driver + 0x30, vehicle) || !vehicle || !ReadMemory(vehicle, table) || !table ||
        !ReadMemory(vehicle + 0x490, kind) || (kind != 1 && kind != 2) || table != movers.vehicles[kind - 1] ||
        !ReadMemory(vehicle + 0x5C0, bound) || bound != driver ||
        !ReadMemory(vehicle + 0x560, opacity) || !(opacity >= 0 && opacity <= 1)) return {};
    return DrivenSample{reinterpret_cast<const void*>(vehicle), opacity, kind == 2, driver};
}

bool IsVehicleMeshAlpha(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0x1F709C0;
}

bool ShowDrivenVehicle(const void* vehicle, void* message, const DrivenSample& local, const PeoplesMovers& movers,
                       unsigned camera_set) noexcept {
    // Camera, vehicle type and the local binding must all agree at the time of the response.
    const auto expected = movers.vehicles[local.bike ? 1 : 0];
    if (camera_set != (local.bike ? 181u : 182u) || !vehicle || vehicle != local.entity ||
        !message || !expected || !local.driver) return false;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto ride = reinterpret_cast<std::uintptr_t>(vehicle);
    const auto reply = reinterpret_cast<std::uintptr_t>(message);
    std::uintptr_t table = 0, driver = 0, current = 0;
    std::uint32_t kind = 0, mode = 0, bound = 0;
    float opacity = 0;
    if (!base || !ReadMemory(reply, table) || table != base + kMeshAlphaMessage ||
        !ReadMemory(reply + 0x10, opacity) || opacity != 0 ||
        !ReadMemory(ride, table) || table != expected || !ReadMemory(ride + 0x490, kind) || kind != (local.bike ? 2u : 1u) ||
        !ReadMemory(ride + 0x4E4, mode) || mode != 2 || !ReadMemory(ride + 0x4FC, bound) || bound != 1 ||
        !ReadMemory(ride + 0x5C0, driver) || driver != local.driver || !ReadMemory(driver, table) || table != base + 0x325E2A0 ||
        !ReadMemory(driver + 0x30, current) || current != ride || !ReadMemory(ride + 0x560, opacity) || opacity != 0) return false;
    // The original handler just stored the same float in this message. Never write the vehicle or its components.
    constexpr float kVisible = 1;
    std::memcpy(static_cast<std::byte*>(message) + 0x10, &kVisible, sizeof kVisible);
    return true;
}

bool IsCarrierMeshAlpha(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0x123C650;
}

bool RidesCarrier(const void* player) noexcept {
    constexpr std::uint32_t kRideFloater = 29;  // the action that DSPlayerRideFloaterActionPlugin starts
    std::uintptr_t controller = 0;
    std::uint32_t action = 0;
    return player && ReadMemory(reinterpret_cast<std::uintptr_t>(player) + 0x5658, controller) && controller &&
           ReadMemory(controller + 0x7548, action) && action == kRideFloater;
}

const void* EntityOf(const void* component) noexcept {
    std::uintptr_t entity = 0;
    return component && ReadMemory(reinterpret_cast<std::uintptr_t>(component) + kEntity, entity)
        ? reinterpret_cast<const void*>(entity) : nullptr;
}

const void* CarrierOfCord(const void* cord) noexcept {
    constexpr std::uintptr_t kCarrier = 0x50, kReferenced = 0x20;  // a reference points into the entity, past its own table
    std::uintptr_t reference = 0;
    return cord && ReadMemory(reinterpret_cast<std::uintptr_t>(cord) + kCarrier, reference) && reference > kReferenced
        ? reinterpret_cast<const void*>(reference - kReferenced) : nullptr;
}

bool OnCarrier(const void* component, const void* carrier, const void* rider) noexcept {
    constexpr std::uintptr_t kParent = 0x80;  // Entity.Parent
    const auto* entity = EntityOf(component);
    if (!carrier || !entity || entity == rider) return false;
    std::uintptr_t parent = 0;
    return entity == carrier || (ReadMemory(reinterpret_cast<std::uintptr_t>(entity) + kParent, parent) &&
                                 parent == reinterpret_cast<std::uintptr_t>(carrier));
}

bool OnPlayer(const void* component, const void* player) noexcept {
    const auto* entity = EntityOf(component);
    if (!player || !entity) return false;
    if (entity == player) return true;
    const auto hanging = HangsFrom(entity);
    return std::find(hanging.above.begin(), hanging.above.begin() + hanging.count, player) != hanging.above.begin() + hanging.count;
}

std::optional<float> AskedOpacity(const void* message) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto at = reinterpret_cast<std::uintptr_t>(message);
    std::uintptr_t table = 0;
    float opacity = 0;
    if (!base || !at || !ReadMemory(at, table) || table != base + kMeshAlphaMessage || !ReadMemory(at + 0x10, opacity) ||
        !(opacity >= 0 && opacity <= 1)) return {};
    return opacity;
}

bool IsBackpackMeshAlpha(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0xF4BCD0;
}

bool IsCargoMeshAlpha(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0x11FFD80;
}

std::optional<WornBox> WornBy(const void* component, const void* player, std::span<const void* const> back, bool pack) noexcept {
    constexpr std::uintptr_t kParent = 0x80, kLocalBox = 0x170;  // of an entity: the one it hangs from, and two corners of its box
    constexpr int kMostLinks = 4;
    WornBox worn{EntityOf(component)};
    if (!worn.entity || !player || worn.entity == player) return {};
    const auto above = [](const void* entity) {
        std::uintptr_t up = 0;
        return entity && ReadMemory(reinterpret_cast<std::uintptr_t>(entity) + kParent, up) ? reinterpret_cast<const void*>(up) : nullptr;
    };
    const auto* from = above(worn.entity);
    const bool his = pack ? (from && from == above(player)) || std::ranges::any_of(back, [&](const void* piece) { return above(piece) == worn.entity; })
                          : std::ranges::find(back, worn.entity) != back.end();
    if (!his) {
        worn.links = 1;
        for (; from != player; from = above(from), ++worn.links)
            if (!from || worn.links == kMostLinks) return {};
    }
    std::array<float, 8> box{};
    const auto frame = ReadEntityFrame(worn.entity);
    if (!frame || !ReadMemory(reinterpret_cast<std::uintptr_t>(worn.entity) + kLocalBox, box)) return {};
    // A box that the game has not measured yet is empty or inside out.
    for (std::size_t i = 0; i < 3; ++i)
        if (!(box[4 + i] - box[i] >= .01f && box[4 + i] - box[i] <= 4 && std::abs(box[i]) <= 4)) return {};
    worn.frame = *frame;
    worn.low = {box[0], box[1], box[2]};
    worn.high = {box[4], box[5], box[6]};
    return worn;
}

Hanging HangsFrom(const void* entity) noexcept {
    constexpr std::uintptr_t kParent = 0x80, kLocalBox = 0x170;
    Hanging now;
    auto up = reinterpret_cast<std::uintptr_t>(entity);
    if (!up) return now;
    std::uintptr_t mover = 0, table = 0;
    if (ReadMemory(up + kMover, mover) && mover && ReadMemory(mover, table)) now.mover = table - reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    now.placed = ReadEntityFrame(entity).has_value();
    ReadMemory(up + kLocalBox, now.box);
    while (now.count < static_cast<int>(now.above.size()) && ReadMemory(up + kParent, up) && up) now.above[now.count++] = reinterpret_cast<const void*>(up);
    return now;
}

bool FillMesh(void* message) noexcept {
    constexpr float kFull = 1;
    const auto now = AskedOpacity(message);
    if (!now || *now == kFull) return false;
    std::memcpy(static_cast<std::byte*>(message) + 0x10, &kFull, sizeof kFull);
    return true;
}

bool DimMesh(void* message, float most) noexcept {
    const auto now = AskedOpacity(message);
    if (!now || !(most >= 0) || !(most < *now)) return false;
    std::memcpy(static_cast<std::byte*>(message) + 0x10, &most, sizeof most);
    return true;
}

bool ShowRiddenCarrier(void* message, std::optional<float> asked) noexcept {
    if (!asked || !(*asked > 0) || AskedOpacity(message) != 0.f) return false;
    // The original handler just stored its zero in this message.
    std::memcpy(static_cast<std::byte*>(message) + 0x10, &*asked, sizeof *asked);
    return true;
}

bool IsVehicleCameraFade(const void* match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0x1F61750;
}

bool IsMotorcycle(const void* vehicle, const PeoplesMovers& movers) noexcept {
    std::uintptr_t table = 0;
    return vehicle && ReadMemory(reinterpret_cast<std::uintptr_t>(vehicle), table) && table && table == movers.vehicles[1];
}

bool KeepVehicleVisible(void* vehicle, const PeoplesMovers& movers) noexcept {
    const auto ride = reinterpret_cast<std::uintptr_t>(vehicle);
    std::uintptr_t table = 0;
    float asked = 0;
    if (!ride || !ReadMemory(ride, table) || !table || (table != movers.vehicles[0] && table != movers.vehicles[1]) ||
        !ReadMemory(ride + 0x564, asked) || !(asked < 0)) return false;
    constexpr float kVisible = 1;
    std::memcpy(static_cast<std::byte*>(vehicle) + 0x564, &kVisible, sizeof kVisible);
    return true;
}

}  // namespace decima
