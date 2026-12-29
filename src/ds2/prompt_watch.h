// The prompts that the game has for a hand on X, Y and B, from the looks at its pad to the hands and to the picture (issue 152).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "core/eyes.h"
#include "core/panel_place.h"
#include "core/prompt_list.h"
#include "core/prompt_pick.h"
#include "decima/prompt_read.h"
#include "render/panel_ui.h"

namespace ds2 {

class PromptWatch {
public:
    // `prompts.pick`, off: then the list is only read, for the status, and a hand answers X alone as before. This one line and its
    // use in Offered go after confirming which hand picks up the item.
    static inline const std::atomic<double>* pick = nullptr;
    static constexpr std::uint64_t kFreshMs = 200;  // five looks of 40 ms. A pad that is not looked at any more offers nothing

    using Ask = std::function<std::string(const std::string&)>;
    // After each look at the pad, on the session's thread. Nothing for a look that proves nothing. `pad` is where the words are.
    void Look(std::uint64_t now, const std::optional<core::PromptList>& look, std::uintptr_t pad, const Ask& ask);
    // For the hands: nothing while the switch is off, and an empty list where nothing is offered.
    std::optional<core::PromptList> Offered(bool walks, std::uint64_t now) const;
    // After the hands have moved: the list stands before him where he looked as it opened, and stays there while the hand picks.
    void Place(const core::PromptPick& hand, const core::EyePair& eyes, bool world);
    bool shown() const { return plane_.has_value(); }
    core::PanelPlane Draw(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const;

private:
    void Publish() const;

    std::optional<core::PromptList> last_;  // one look alone is not believed
    core::PromptCard card_;                 // what two looks agreed on, with its words
    std::uint64_t at_ = 0;                  // when they last did
    std::uint64_t opened_ = 0, pressed_ = 0;
    std::optional<core::PanelPlane> plane_;
    bool pressing_ = false;
};

// For `vr status`: the switch, the prompts of now with their words and whether a hand may press them, the list and its lit row, how
// often one has opened and how often a hand pressed. As they were at the last look, whose time is `at` once two looks agreed.
std::string PromptsJson();

}  // namespace ds2
