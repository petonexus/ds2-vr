#include "decima/scene_pause.h"

#include <atomic>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uint32_t kBack = 1u << (156 - 128), kMenus = 1u << (158 - 128) | 1u << (159 - 128);
constexpr std::size_t kDown = 0x1980, kPressed = 0x19B0, kWord = 128 / 8;  // one bit for each function

std::uintptr_t Functions(std::uintptr_t image) noexcept {
    std::uintptr_t ui = 0, functions = 0;
    return ReadMemory(image + 0x623EBF8, ui) && ui && ReadMemory(ui + 0xD8, functions) ? functions : 0;
}

}  // namespace

std::uint32_t* JustPressed(std::uintptr_t image) noexcept {
    const auto functions = Functions(image);
    std::uint32_t word = 0;
    const auto at = functions + kPressed + kWord;
    return functions && at % alignof(std::uint32_t) == 0 && ReadMemory(at, word) ? reinterpret_cast<std::uint32_t*>(at) : nullptr;
}

BackAside::BackAside(std::uint32_t* pressed) noexcept
    : pressed_(pressed && std::atomic_ref(*pressed).fetch_and(~kBack) & kBack ? pressed : nullptr) {}

BackAside::~BackAside() {
    if (pressed_) std::atomic_ref(*pressed_).fetch_or(kBack);
}

ScenePause ReadScenePause(std::uintptr_t image) noexcept {
    ScenePause now;
    std::uint32_t down = 0;
    if (const auto functions = Functions(image); functions && ReadMemory(functions + kDown + kWord, down)) now.menu_down = (down & kMenus) != 0;
    std::uintptr_t parts = 0, skip = 0;
    std::uint8_t runs = 0;
    if (ReadMemory(image + 0xA1DED00, parts) && parts && ReadMemory(parts + 0x180, skip) && skip && ReadMemory(skip + 0x31, runs) && runs <= 1)
        now.offered = runs == 1;
    return now;
}

}  // namespace decima
