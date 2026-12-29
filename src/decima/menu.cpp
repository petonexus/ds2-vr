#include "decima/menu.h"

#include <windows.h>

#include <atomic>

#include "decima/private_room.h"
#include "decima/splash.h"

namespace decima {
namespace {

template <class Value>
bool ReadMenuMemory(std::uintptr_t address, Value& value) {
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                        &value, sizeof value, nullptr);
}

std::optional<bool> ReadOwnedMenu(std::uintptr_t base, std::uintptr_t slot, std::uintptr_t& observed) {
    std::uintptr_t ui = 0, menus = 0, controller = 0, table = 0;
    MenuTransitions snapshot{};
    if (!ReadMenuMemory(slot, ui) || !ReadMenuMemory(ui, menus) || !menus ||
        !ReadMenuMemory(menus + offsetof(MenuManager, controller), controller) ||
        (observed && observed != controller) || !ReadMenuMemory(controller, snapshot)) return {};
    observed = controller;
    std::memcpy(&table, &snapshot, sizeof table);
    if (table != base + 0x32C0D30 || snapshot.count < 0 || snapshot.count > 16 ||
        snapshot.opening < 0 || snapshot.opening > 8 || snapshot.closing < 0 || snapshot.closing > 8) return {};
    return snapshot.mode == 0 && snapshot.count == 0 && snapshot.Ready();
}

std::atomic<bool> g_room_through = false;

// Without the object of the states, as before the title, there is nothing to say.
bool Playing() {
    const auto states = ReadGameStates();
    return !states || states->Playing(g_room_through && states->InRoom() && RoomPlace());
}

std::optional<bool> RootMenuIdle(const void* ui_load, const void* controller_update) {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (reinterpret_cast<std::uintptr_t>(ui_load) != base + 0x183077A ||
        reinterpret_cast<std::uintptr_t>(controller_update) != base + 0x14A5CB0) return {};
    const auto slot = reinterpret_cast<std::uintptr_t>(SplashUI::Global(ui_load));
    if (slot != base + 0x623EBF8) return {};
    std::uintptr_t controller = 0;
    const auto first = ReadOwnedMenu(base, slot, controller);
    // Require a second clear read from the same controller before trusting a cross-thread sample.
    return first == true ? ReadOwnedMenu(base, slot, controller) : first;
}

}  // namespace

std::optional<GameStates> ReadGameStates() {
    std::uintptr_t states = 0;
    GameStates now;
    if (!ReadMenuMemory(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x623E4C0, states) ||
        !ReadMenuMemory(states + 0x160, now)) return {};
    return now;
}

void LetRoom(bool through) noexcept { g_room_through = through; }

ExitNotice::ExitNotice(const void* confirmed, const void* loop) {
    // Two independently matched RIP-relative instructions. The loop tests
    // this byte before continuing. All known setters write one to request exit.
    const auto address = [](const void* site, std::uintptr_t length) -> std::uintptr_t {
        const auto start = reinterpret_cast<std::uintptr_t>(site);
        if (!start || start > UINTPTR_MAX - length) return 0;
        const auto next = start + length;
        std::int32_t delta = 0;
        if (!ReadMenuMemory(next - 5, delta) || delta <= 0 || next > UINTPTR_MAX - delta) return 0;
        return next + delta;
    };
    const auto target = address(confirmed, 19);
    std::uint8_t state = 0;
    if (target && target == address(loop, 7) && ReadMenuMemory(target, state) && !state) byte_ = target;
}

bool ExitNotice::Posted() const {
    std::uint8_t state = 0;
    return byte_ && ReadMenuMemory(byte_, state) && state == 1;
}

std::optional<bool> ExplorationMenuClear(const void* ui_load, const void* controller_update) {
    const auto idle = RootMenuIdle(ui_load, controller_update);
    return idle == true ? Playing() : idle;
}

std::optional<bool> SceneClear(const void* ui_load, const void* controller_update) {
    const auto idle = RootMenuIdle(ui_load, controller_update);
    if (idle != true) return idle;
    const auto states = ReadGameStates();
    return states ? std::optional(states->OnlyActs()) : std::nullopt;
}

InRoom ReadInRoom(const void* ui_load, const void* controller_update) {
    const auto states = ReadGameStates();
    const bool there = states && states->InRoom();
    return {there, there && states->Playing(true) && RootMenuIdle(ui_load, controller_update) == true};
}

namespace {

// Where the way back to the body stands: 0 the choice, 1 the black part behind it. While nothing else has the picture, or none.
std::optional<std::uint32_t> StageOfTheWayBack(std::uintptr_t image, const GameStates& now) {
    std::uintptr_t missions = 0, machines = 0, way = 0, table = 0;
    std::uint32_t stage = 0;
    const bool read = now.OnTheWayBack() && ReadMenuMemory(image + 0x623EB50, missions) && ReadMenuMemory(missions + 0x38, machines) &&
                      ReadMenuMemory(machines + 0x10, way) && ReadMenuMemory(way, table) && table == image + 0x32A4B20 &&
                      ReadMenuMemory(way + 0x58, stage);
    return read ? std::optional(stage) : std::nullopt;
}

std::optional<GameStates> ReadStatesAt(std::uintptr_t image) {
    std::uintptr_t states = 0;
    GameStates now;
    return ReadMenuMemory(image + 0x623E4C0, states) && ReadMenuMemory(states + 0x160, now) ? std::optional(now) : std::nullopt;
}

}  // namespace

bool ChoosesTheWayBackAt(std::uintptr_t image) {
    const auto now = ReadStatesAt(image);
    return now && StageOfTheWayBack(image, *now) == 0u;
}

bool KeepsItDarkAt(std::uintptr_t image) {
    const auto now = ReadStatesAt(image);
    return now && StageOfTheWayBack(image, *now) == 1u;
}

bool ChoosesTheWayBack(const void* ui_load, const void* controller_update) {
    return RootMenuIdle(ui_load, controller_update) == true &&
           ChoosesTheWayBackAt(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
}

}  // namespace decima
