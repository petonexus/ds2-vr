#include "ds2/prompt_icons.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>

#include "core/json.h"
#include "decima/memory.h"
#include "decima/prompt_icon.h"
#include "ds2/find.h"
#include "ds2/player_fit.h"
#include "ds2/prompt_choice.h"
#include "ds2/prompt_pictures.h"
#include "ds2/room_ring.h"

namespace ds2 {
namespace {

using decima::PadButton;

constexpr std::uint64_t kFreshMs = 250;
std::atomic<std::uint64_t> g_world_at = 0, g_controls_at = 0, g_changed = 0, g_missing = 0;
std::atomic<std::uint64_t> g_seen[2] = {};  // the buttons that prompts asked for, a tap and a hold: a bit for each from 100 up
std::atomic<std::uint64_t> g_kinds = 0, g_again = 0;  // kinds of binding asked for in prompts, a bit each; words laid out again
std::atomic<bool> g_hooked = false;
decima::PromptWords* g_words = nullptr;
thread_local int t_labels = 0;  // a prompt is laid out on this thread now. The icons of menus and help lines are left alone

// What each place among the prompts showed when its words were last laid out here.
struct Laid {
    void* label = nullptr;
    std::uintptr_t words = 0;
    std::uint64_t look = 0;
    std::uint64_t at = 0;
};
thread_local std::array<Laid, decima::kPromptPlaces> t_laid{};

bool Fresh(const std::atomic<std::uint64_t>& since, std::uint64_t now) {
    const auto at = since.load(std::memory_order_relaxed);
    return at && (at > now || now - at <= kFreshMs);
}
bool World(std::uint64_t now) { return Fresh(g_world_at, now); }

const std::atomic<double>*g_own = nullptr, *g_hands = nullptr, *g_places = nullptr;
int Number(const std::atomic<double>* value, int otherwise) { return value ? static_cast<int>(value->load()) : otherwise; }

// How the buttons are named now. Words laid out under another look are laid out again.
struct Look {
    bool world = false;
    int own = 0;  // of `prompts.own`, and 0 without the controllers of the headset
    PictureStyle style;
    std::uint64_t Mark() const {
        const int flags = int{world} | own << 1 | (own && !style.hands) << 3 | (own && style.by_place) << 4;
        return static_cast<std::uint64_t>(flags) | (own ? style.controls.Packed() << 5 : 0);
    }
};
Look LookNow(std::uint64_t now) {
    Look look{.world = World(now)};
    if (Fresh(g_controls_at, now)) look.own = std::clamp(Number(g_own, 1), 0, 2);
    look.style = {.hands = Number(g_hands, 1) != 0, .by_place = Number(g_places, 0) != 0};
    if (look.own) look.style.controls = PlayerControls();
    return look;
}

// The controller's button that presses `asked`, as core::WorldButtons has it. The left Y, held, is the game's Y held.
int WorldName(int asked, bool hold, int function) {
    const bool side = function >= decima::kFirstSideAction && function <= decima::kLastSideAction;
    switch (static_cast<PadButton>(asked)) {
        // A strap and a piece of cargo are held by the grips, which are the shoulder buttons in the menus. A gun keeps its triggers.
        case PadButton::LeftTrigger: return side ? static_cast<int>(PadButton::LeftShoulder) : asked;
        case PadButton::RightTrigger: return side ? static_cast<int>(PadButton::RightShoulder) : asked;
        case PadButton::Y: return static_cast<int>(hold ? PadButton::Y : PadButton::A);
        case PadButton::A: return static_cast<int>(PadButton::RightStick);
        case PadButton::Right: return static_cast<int>(hold ? PadButton::Right : PadButton::Y);
        default: return asked;
    }
}

struct Inside {
    Inside() { ++t_labels; }
    ~Inside() { --t_labels; }
};

// The game lays the words out by itself too, over and over while the player changes between devices.
void OnPromptWords(live::Original<decima::PromptWords>& original, void* label, int place, std::uint8_t again) {
    const Inside inside;
    original(label, place, again);
    std::uintptr_t words = 0;
    if (place < 0 || place >= decima::kPromptPlaces ||
        !decima::ReadMemory(reinterpret_cast<std::uintptr_t>(label) + decima::kPromptWordsShown, words)) return;
    auto& laid = t_laid[place];
    if (!again && laid.label == label && laid.words == words) return;  // it left them as they were
    const auto now = GetTickCount64();
    laid = {label, words, LookNow(now).Mark(), now};
}

std::uintptr_t OnPromptLabel(live::Original<decima::PromptLabel>& original, void* label, float seconds, int place) {
    const Inside inside;
    const auto answer = original(label, seconds, place);
    std::uintptr_t words = 0;
    const auto shown = reinterpret_cast<std::uintptr_t>(label) + decima::kPromptWordsShown;
    if (place < 0 || place >= decima::kPromptPlaces || !decima::ReadMemory(shown, words) || !words) return answer;
    // The words were laid out before this, most often as the prompt appeared, with the game's own buttons. Once more here for
    // each change of them or of the layout. Never more than ten times a second, whatever the game does with the string.
    auto& laid = t_laid[place];
    const auto now = GetTickCount64();
    const auto look = LookNow(now).Mark();
    const bool ours = laid.label == label && laid.look;
    if (laid.label == label && laid.words == words && laid.look == look) return answer;
    if (look || ours) {
        if (laid.at && now - laid.at < 100) return answer;
        g_words(label, place, 1);
        ++g_again;
        if (!decima::ReadMemory(shown, words)) words = 0;
        laid.at = now;
    }
    laid = {label, words, look, laid.at};
    return answer;
}

const void* OnButtonIcon(live::Original<decima::ButtonIcon>& original, void* icons, const void* binding, std::uint8_t hold,
                         int function) {
    decima::ButtonBinding asked{};
    const bool prompt = t_labels > 0;
    const auto look = LookNow(GetTickCount64());
    if ((!prompt && look.own < 2) || hold > 1 || !decima::ReadMemory(reinterpret_cast<std::uintptr_t>(binding), asked))
        return original(icons, binding, hold, function);
    if (prompt && asked.kind >= 0 && asked.kind < 64) g_kinds |= 1ull << asked.kind;
    if (asked.kind != decima::ButtonBinding::kGamepad && asked.kind != decima::ButtonBinding::kOtherGamepad)
        return original(icons, binding, hold, function);
    if (prompt && asked.button >= 100 && asked.button < 164) g_seen[hold] |= 1ull << (asked.button - 100);
    if (prompt) NoteRoomPrompt(asked.button, hold != 0, function);
    if (look.own) {
        const auto art = PictureOf({asked.button, hold != 0, function}, look.world, look.style);
        if (const void* picture = art ? PromptPicture(*art, hold != 0) : nullptr) return picture;
        if (!prompt) return original(icons, binding, hold, function);
    }
    const int button = look.world ? WorldName(asked.button, hold != 0, function) : asked.button;
    if (button == asked.button) return original(icons, binding, hold, function);
    asked.button = button;
    const auto* icon = original(icons, &asked, hold, function);
    if (!decima::HasButtonPicture(icon, hold)) {
        ++g_missing;
        return original(icons, binding, hold, function);
    }
    ++g_changed;
    return icon;
}

}  // namespace

void StartPromptIcons(const live::Host& host) {
    auto* label = Find(host, decima::kPromptLabel);
    auto* icon = Find(host, decima::kButtonIcon);
    g_words = reinterpret_cast<decima::PromptWords*>(Find(host, decima::kPromptWords));
    // All or none: without the first, menus would get the world's names too.
    g_hooked = label && icon && g_words && live::Hook<OnPromptLabel>::Set(host, label) &&
               live::Hook<OnPromptWords>::Set(host, reinterpret_cast<void*>(g_words)) && live::Hook<OnButtonIcon>::Set(host, icon);
    if (!g_hooked) host.log("prompts: they go on naming the game's own buttons");
    g_own = host.value("prompts.own", 1);
    g_hands = host.value("prompts.hands", 1);
    g_places = host.value("prompts.places", 0);
    if (g_hooked && !StartPromptPictures(host)) host.log("prompts: no pictures of our own");
}

void NameWorldButtons(bool world, bool holds, std::uint64_t now) noexcept {
    g_controls_at = world || holds ? now : 0;
    g_world_at = world ? now : 0;
}

std::string PromptIconsJson(std::uint64_t now) {
    const auto list = [](std::uint64_t seen, int first = 100) {
        std::string text = "[";
        for (; seen; seen &= seen - 1) text += (text.size() > 1 ? ", " : "") + std::to_string(first + std::countr_zero(seen));
        return text + "]";
    };
    return core::Json().Add("hooked", g_hooked.load()).Add("world", World(now)).Raw("taps", list(g_seen[0]))
        .Raw("holds", list(g_seen[1])).Raw("kinds", list(g_kinds, 0)).Add("again", g_again.load()).Add("changed", g_changed.load()).Add("missing", g_missing.load())
        .Add("own", LookNow(now).own).Raw("pictures", PromptPicturesJson()).Text();
}

}  // namespace ds2
