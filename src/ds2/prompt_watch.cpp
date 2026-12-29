#include "ds2/prompt_watch.h"

#include <algorithm>
#include <mutex>
#include <utility>

#include "core/fists.h"
#include "core/json.h"

namespace ds2 {
namespace {

// Match the cargo list in ds2/cargo_view.cpp. Check placement in a headset.
constexpr float kAway = 1.1f, kBelow = 10, kPixel = .00085f;

std::mutex g_lock;
std::string g_status = "{}";  // written by the session's thread, read by the status

bool Picks() { return PromptWatch::pick && PromptWatch::pick->load() != 0; }

}  // namespace

void PromptWatch::Look(std::uint64_t now, const std::optional<core::PromptList>& look, std::uintptr_t pad, const Ask& ask) {
    if (!look) return;
    auto seen = *look;
    // B is also the blow. The game's list of enemies for a blow is the only word on them that the mod has, and it says "nobody" only
    // once it is known to work (core::EnemyWatch). Without that word B waits for the button itself.
    std::optional<bool> clear;
    for (std::size_t i = 0; i < seen.count; ++i) {
        auto& prompt = seen.items[i];
        if (prompt.button != core::PromptButton::B || !prompt.ready) continue;
        if (!clear) {
            const auto fists = ask ? core::ReadFists(ask(core::FistRequest())) : core::FistReport{};
            clear = fists.reachable == false && !fists.fighting;
        }
        prompt.ready = *clear;
    }
    // A prompt that is no longer safe to press is so at once, and only a new one needs two looks.
    for (std::size_t i = 0; i < card_.list.count; ++i) {
        auto& known = card_.list.items[i];
        const auto end = seen.items.begin() + static_cast<std::ptrdiff_t>(seen.count);
        const auto found = std::find_if(seen.items.begin(), end, [&](const core::Prompt& prompt) { return prompt.Same(known); });
        if (found != end && !found->ready) known.ready = false;
    }
    if (std::exchange(last_, seen) == seen) {
        at_ = now;
        if (card_.list != seen) {
            card_.list = seen;
            card_.names = {};
            static const auto words = decima::ResolvePromptText();
            for (std::size_t i = 0; words && i < seen.count; ++i) card_.names[i] = decima::ReadPromptName(pad, seen.items[i].key, *words);
        }
    }
    Publish();
}

std::optional<core::PromptList> PromptWatch::Offered(bool walks, std::uint64_t now) const {
    if (!Picks()) return {};
    return walks && now >= at_ && now - at_ <= kFreshMs ? card_.list : core::PromptList{};
}

void PromptWatch::Place(const core::PromptPick& hand, const core::EyePair& eyes, bool world) {
    if (hand.pressing() && !std::exchange(pressing_, hand.pressing())) ++pressed_;
    pressing_ = hand.pressing();
    const auto* list = world ? hand.shown() : nullptr;
    if (!list || card_.list.count < 2) return plane_.reset();
    // The hand hears of a new list with the next picture. Until then the lit row stays.
    if (*list == card_.list) card_.lit = hand.picked();
    if (plane_) return;
    ++opened_;
    plane_ = core::PanelBefore(eyes, kAway, kBelow, render::kPromptsWidth * kPixel, static_cast<float>(render::PromptsHeight(list->count)) * kPixel);
}

core::PanelPlane PromptWatch::Draw(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const {
    ui.PromptList(card_);
    width = render::kPromptsWidth;
    height = render::PromptsHeight(card_.list.count);
    auto plane = *plane_;
    plane.height = static_cast<float>(height) * kPixel;  // one more or one less prompt while it stands
    return plane;
}

void PromptWatch::Publish() const {
    std::string rows;
    for (std::size_t i = 0; i < card_.list.count; ++i) {
        const auto& prompt = card_.list.items[i];
        rows += (i ? ", " : "") + core::Json().Add("button", prompt.button == core::PromptButton::X ? "X" : prompt.button == core::PromptButton::Y ? "Y" : "B")
            .Add("function", prompt.function).Add("key", prompt.key).Add("hold", prompt.hold).Add("ready", prompt.ready)
            .Add("name", card_.Name(i)).Text();
    }
    auto status = core::Json().Add("on", Picks()).Raw("offered", '[' + rows + ']').Add("at", at_)
        .Add("shown", shown()).Add("lit", card_.lit).Add("opened", opened_).Add("pressed", pressed_).Text();
    const std::lock_guard lock(g_lock);
    g_status = std::move(status);
}

std::string PromptsJson() {
    const std::lock_guard lock(g_lock);
    return g_status;
}

}  // namespace ds2
