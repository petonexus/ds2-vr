#include "ds2/menu_pointer.h"

#include <windows.h>

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "core/json.h"
#include "core/live.h"
#include "decima/menu_mouse.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kHoldMs = 3000;

std::mutex g_lock;
struct {
    std::optional<decima::MenuMousePlaces> places;
    bool hooked = false;
    std::array<std::int32_t, 2> at{};
    std::uint64_t until = 0;
    unsigned tests = 0, pointed = 0;  // how often the menus asked what is under the mouse, and how often with this place
} g_state;  // under the lock

bool OnMouseTest(live::Original<decima::MenuMouseTest>& original, void* menu_mouse, void* system, int function) {
    if (function != decima::kMouseOver) return original(menu_mouse, system, function);
    std::optional<std::array<std::int32_t, 2>> at;
    {
        const std::lock_guard lock(g_lock);
        ++g_state.tests;
        if (GetTickCount64() < g_state.until) at = g_state.at;
    }
    if (!at) return original(menu_mouse, system, function);
    const decima::MenuPointer pointer(*g_state.places, *at);  // the places never change once the hook is set
    const bool answer = original(menu_mouse, system, function);
    const std::lock_guard lock(g_lock);
    g_state.pointed += pointer.points();
    return answer;
}

const char* Point(const live::Host& host, std::string_view words, const std::optional<decima::MenuMouse>& mouse) {
    if (words == "off") {
        g_state.until = 0;
        return nullptr;
    }
    float x = -1, y = -1;
    const auto* end = words.data() + words.size();
    auto read = std::from_chars(words.data(), end, x);
    if (read.ec == std::errc{} && read.ptr != end && *read.ptr == ' ') read = std::from_chars(read.ptr + 1, end, y);
    if (read.ec != std::errc{} || read.ptr != end || !(x >= 0 && x <= 1 && y >= 0 && y <= 1))
        return "two parts of the window, from 0 to 1";
    RECT area{};
    if (!mouse || !GetClientRect(static_cast<HWND>(mouse->window), &area) || area.right <= 0 || area.bottom <= 0)
        return "the menus' mouse cannot be read";
    if (!g_state.hooked) {
        auto* test = Find(host, decima::kMenuMouseTest);
        g_state.hooked = test && live::Hook<OnMouseTest>::Set(host, test);
    }
    if (!g_state.hooked) return "the menus' test was refused";
    g_state.at = {static_cast<std::int32_t>(x * static_cast<float>(area.right)), static_cast<std::int32_t>(y * static_cast<float>(area.bottom))};
    g_state.until = GetTickCount64() + kHoldMs;
    return nullptr;
}

}  // namespace

bool MenuPointerCommand(const live::Host& host, const char* request, char* answer, std::size_t size) {
    constexpr std::string_view kPoint = "menu point ";
    const std::string_view asked = request;
    const bool points = asked.starts_with(kPoint);
    if (!points && asked != "menu mouse") return false;
    const std::lock_guard lock(g_lock);
    if (!g_state.places)
        g_state.places = decima::ResolveMenuMouse(Find(host, decima::kMenuMouseTest), Find(host, decima::kMenuHover));
    const auto mouse = g_state.places ? decima::ReadMenuMouse(*g_state.places) : std::nullopt;
    const char* why = points ? Point(host, asked.substr(kPoint.size()), mouse) : mouse ? nullptr : "the menus' mouse cannot be read";
    core::Json json;
    json.Add("ok", !why).Add("found", g_state.places.has_value()).Add("tests", g_state.tests).Add("pointed", g_state.pointed);
    if (why) json.Add("why", why);
    if (mouse) {
        json.Raw("at", "[" + std::to_string(mouse->at[0]) + ", " + std::to_string(mouse->at[1]) + "]").Add("present", mouse->present)
            .Add("mouse_used", mouse->mouse_used).Add("pad_used", mouse->pad_used).Add("over", mouse->over).Add("first", mouse->first);
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
