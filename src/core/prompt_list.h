// What the game offers on X, Y and B on foot, as a hand may answer it and as the headset lists it.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace core {

enum class PromptButton : std::uint8_t { X, Y, B };

struct Prompt {
    unsigned function = 0, key = 0;  // the game's own numbers for what the button does and for the text of the prompt
    PromptButton button = PromptButton::X;
    bool hold = false;               // the game wants the button held, or else a tap of it
    bool ready = false;              // a press would do this and nothing else. One that is not is shown and never pressed
    bool Same(const Prompt& other) const {
        return function == other.function && key == other.key && button == other.button && hold == other.hold;
    }
    bool operator==(const Prompt&) const = default;
};

struct PromptList {
    static constexpr std::size_t kMost = 5;
    std::array<Prompt, kMost> items{};  // the first `count`; the rest are empty
    std::size_t count = 0;
    void Add(const Prompt& prompt) {
        if (count < kMost) items[count++] = prompt;
    }
    bool operator==(const PromptList&) const = default;
};

// The list as it is drawn: the names are the game's own, and an empty one gets the mod's word for that key.
struct PromptCard {
    PromptList list;
    std::array<std::array<char, 64>, PromptList::kMost> names{};
    std::size_t lit = 0;
    std::string_view Name(std::size_t row) const {
        const auto& name = names[row];
        return {name.data(), static_cast<std::size_t>(std::find(name.begin(), name.end(), '\0') - name.begin())};
    }
    bool operator==(const PromptCard&) const = default;
};

// The button of the controllers that does the same in the world (core/world_buttons.h): the game's Y is right A as a tap and left Y
// as a hold.
constexpr const char* ControllerLetter(const Prompt& prompt) {
    switch (prompt.button) {
        case PromptButton::X: return "X";
        case PromptButton::Y: return prompt.hold ? "Y" : "A";
        case PromptButton::B: return "B";
    }
    return "";
}

}  // namespace core
