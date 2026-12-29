// The startup logo menu in build 1.10.89.0. See the splash section of the hook map.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace decima {

struct SplashMenu {
    static constexpr std::size_t kUpdateSlot = 20;
    void* const* methods;
    std::byte before_phase[0xc8 - sizeof(methods)];
    std::uint8_t phase;
    std::byte before_duration[0x110 - 0xc9];
    float duration;
    std::byte before_elapsed[0x124 - 0x114];
    float elapsed;
    std::uint8_t can_skip;
    std::uint8_t skipping;

    bool Matches(void* update) const { return methods && methods[kUpdateSlot] == update; }
    bool FirstLogo() const { return phase == 3 && can_skip == 1 && skipping == 0; }
    float Shortened(float seconds) const {
        if (!(elapsed >= 0 && std::isfinite(duration) && duration > elapsed && seconds > 0)) return seconds;
        const float remaining = duration - elapsed;
        return remaining > seconds ? remaining : seconds;
    }
};

static_assert(offsetof(SplashMenu, phase) == 0xc8);
static_assert(offsetof(SplashMenu, duration) == 0x110);
static_assert(offsetof(SplashMenu, elapsed) == 0x124);
static_assert(offsetof(SplashMenu, can_skip) == 0x128);
static_assert(offsetof(SplashMenu, skipping) == 0x129);

// The title request can be rejected even when the splash allows skipping. These are the
// five busy checks common to both paths through the root menu controller.
struct MenuTransitions {
    static constexpr std::uint8_t kTitle = 0x25, kSplash = 0x26;
    std::byte before_mode[0x18];
    std::uint8_t mode;
    std::byte before_stack[0x30 - 0x19];
    struct Page {
        std::uint8_t id, flag;
    } stack[16];
    std::int32_t count;
    std::byte before_pages[0x74 - 0x54];
    std::uint8_t pages[8];
    std::int32_t opening;
    std::uint8_t closing_pages[8];
    std::int32_t closing;
    std::byte before_flags[0x122 - 0x8c];
    std::uint8_t entering, leaving;
    std::byte before_queued[0x136 - 0x124];
    std::uint8_t queued;

    int Top() const { return count > 0 && count <= 16 ? stack[count - 1].id : -1; }
    int Next() const { return opening > 0 && opening <= 8 ? pages[opening - 1] : -1; }
    int Leaving() const { return closing > 0 && closing <= 8 ? closing_pages[closing - 1] : -1; }
    bool Ready() const { return !queued && !entering && !leaving && opening == 0 && closing == 0; }
    // The map and its ring share these pages. A selection opens a fourth page.
    bool TerminalMap() const {
        return mode == 1 && Ready() && count == 3 && stack[0].id == 2 && stack[1].id == 16 && stack[2].id == 28;
    }
    // A counter visit can replace its whole stack. The order list (2,6) even draws a map
    // next to the rows. Only the route simulator above it (8) owns a moving cursor.
    bool TerminalPage() const {
        if (mode != 1 || !Ready() || count < 1 || count > 16) return false;
        switch (stack[0].id) {
            case 2: return count >= 2 && !(count == 2 && Top() == 16);
            case 4: case 5: case 10: case 23: return true;  // counter, cargo, interaction, preparations
            default: return false;
        }
    }
    bool RouteMap() const { return TerminalPage() && Top() == 8; }
    bool DirectionalList() const {
        if (mode != 1 || !Ready()) return false;
        if (TerminalPage()) return !TerminalMap() && !RouteMap();
        // Keep the native stick on the title screen. Its Options page still uses directions.
        if (count == 1) return Top() == 17 || Top() == 19;
        return count == 2 && ((stack[0].id == kTitle && Top() == 33) ||
                              ((stack[0].id == 17 || stack[0].id == 19) && Top() == 18));
    }
    bool TitlePending() const { return opening == 1 && pages[0] == kTitle; }
};

struct MenuManager {
    std::byte before_controller[0x19b8];
    const MenuTransitions* controller;
};

struct SplashUI {
    const MenuManager* menus;

    // The title branch loads this same global on every request. Only retain its address.
    static const SplashUI* const* Global(const void* instruction) {
        if (!instruction) return nullptr;
        const auto* bytes = static_cast<const std::byte*>(instruction);
        std::int32_t displacement;
        std::memcpy(&displacement, bytes + 3, sizeof displacement);
        if (!displacement) return nullptr;
        const auto slot = reinterpret_cast<std::uintptr_t>(bytes + 7) + static_cast<std::intptr_t>(displacement);
        return reinterpret_cast<const SplashUI* const*>(slot);
    }
};

static_assert(offsetof(MenuTransitions, mode) == 0x18);
static_assert(offsetof(MenuTransitions, stack) == 0x30);
static_assert(offsetof(MenuTransitions, count) == 0x50);
static_assert(offsetof(MenuTransitions, closing_pages) == 0x80);
static_assert(offsetof(MenuTransitions, pages) == 0x74);
static_assert(offsetof(MenuTransitions, opening) == 0x7c);
static_assert(offsetof(MenuTransitions, closing) == 0x88);
static_assert(offsetof(MenuTransitions, entering) == 0x122);
static_assert(offsetof(MenuTransitions, leaving) == 0x123);
static_assert(offsetof(MenuTransitions, queued) == 0x136);
static_assert(offsetof(MenuManager, controller) == 0x19b8);

}  // namespace decima
