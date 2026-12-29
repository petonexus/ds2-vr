// The pause of a scene. The game opens it only while a part of the scene runs that it lets the player skip, and from there the back
// button opens it as well as the menu's.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// SkipSequenceEventInstance, slot 9: once per frame of such a part. It reads the buttons and opens page 13, the game's pause.
inline constexpr Signature kUpdateSkipEvent{
    "SkipSequenceEventInstance update",
    "48 8B C4 48 89 58 18 48 89 68 20 56 57 41 54 41 56 41 57 48 81 EC 90 00 00 00 48 8B 71 40 48 8D 15 ?? ?? ?? ?? 4C 8B 71 38 "
    "48 8B F9 48 8B 0D"};
using UpdateSkipEvent = void(void* event, float seconds);

// The word that says which of the game's functions 128 to 159 were just pressed, with the back button's (156). Null without its table.
std::uint32_t* JustPressed(std::uintptr_t image) noexcept;

// While it lives nobody has just pressed the back button. What comes later in the frame sees the press as ever.
class BackAside {
public:
    explicit BackAside(std::uint32_t* pressed) noexcept;  // null does nothing
    ~BackAside();
    BackAside(const BackAside&) = delete;
    BackAside& operator=(const BackAside&) = delete;
    bool took() const { return pressed_ != nullptr; }

private:
    std::uint32_t* pressed_;
};

// Both empty when they cannot be read.
struct ScenePause {
    std::optional<bool> menu_down;  // the menu button, as the game's own functions have it (158 and 159)
    std::optional<bool> offered;    // whether a part to skip runs, in a scene or in a film. Whether it asks for the pause first is not read
};
ScenePause ReadScenePause(std::uintptr_t image) noexcept;

}  // namespace decima
