// The button that a prompt of the game names, through the hooks themselves.
#include "ds2/prompt_icons.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "core/ideas.h"
#include "decima/prompt_icon.h"
#include "decima/ui_picture.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "prompt icons: %s\n", why);
    std::exit(1);
}

struct Icon {
    unsigned char head[0x30]{};
    std::uintptr_t picture = 1;
    unsigned char between[0x18]{};
    std::uintptr_t held = 1;
    unsigned char rest[0x18]{};
};
static_assert(offsetof(Icon, held) == 0x50);

Icon g_icons[200];
int g_function = 178;  // EDSFunction: what the prompt is for
int g_label_place = 0, g_icon_place = 0, g_said = 0, g_layouts = 0;
bool g_known_icon = true;
std::uintptr_t (*g_label)(void*, float, int) = nullptr;
const void* (*g_icon)(void*, const void*, std::uint8_t, int) = nullptr;
void (*g_relay)(void*, int, std::uint8_t) = nullptr;  // the words as the game calls them, through the hook
std::atomic<int> g_inside = 0;

const void* GameIcon(void*, const void* binding, std::uint8_t, int) {
    return &g_icons[static_cast<const decima::ButtonBinding*>(binding)->button];
}

struct Label {
    decima::ButtonBinding binding;
    std::uint8_t hold;
    const void* answer;
    unsigned char between[0x408 - 0x28];
    std::uintptr_t words;
};
static_assert(offsetof(Label, words) == decima::kPromptWordsShown);
std::uintptr_t g_strings = 0x1000;

// The icon is asked for only while the words are laid out, and each time they are a new string.
void GameWords(void* label, int place, std::uint8_t again) {
    Check(place == 3 && again == 1, "the words are laid out again in full");
    auto& it = *static_cast<Label*>(label);
    it.answer = g_icon(nullptr, &it.binding, it.hold, g_function);
    it.words = ++g_strings;
    ++g_layouts;
}

// In its frames the label asks for no icon: its words did not change.
std::uintptr_t GameLabel(void*, float seconds, int place) {
    Check(seconds == .25f && place == 3, "the label's own arguments reach it");
    return 7;
}

// The game's makers of a picture. The last pixels copied are the picture's.
bool g_known_makers = true, g_room = true;
int g_made = 0;
int g_card = 0;
void* MakeCard(void*, void** made, const std::uint32_t*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {
    *made = g_room ? &g_card : nullptr;
    return made;
}
void CopyToCard(void*, void*, const void*, std::uint32_t row, std::uint32_t) { g_card = static_cast<int>(row / 4); }
void* NewTexture(void*, void* memory) { return memory; }
void FillTexture(void*, void*, const std::uint32_t*) {}
void* NewPicture(void* memory, void*) {
    std::memcpy(static_cast<char*>(memory) + decima::kUiTextureWidth, &g_card, 4);
    std::memcpy(static_cast<char*>(memory) + decima::kUiTextureHeight, &g_card, 4);
    ++g_made;
    return memory;
}
void* Maker(const char* name) {
    if (!g_known_makers) return nullptr;
    if (name == decima::kMakeCardTexture.name) return reinterpret_cast<void*>(&MakeCard);
    if (name == decima::kCopyToCard.name) return reinterpret_cast<void*>(&CopyToCard);
    if (name == decima::kNewTexture.name) return reinterpret_cast<void*>(&NewTexture);
    if (name == decima::kFillTexture.name) return reinterpret_cast<void*>(&FillTexture);
    return name == decima::kNewUiTexture.name ? reinterpret_cast<void*>(&NewPicture) : nullptr;
}
std::map<std::string, std::atomic<double>> g_numbers;

live::Host FakeHost() {
    live::Host host{};
    host.inside = &g_inside;
    host.find = [](const char* name, const char*) -> void* {
        if (name == decima::kPromptLabel.name) return &g_label_place;
        if (name == decima::kPromptWords.name) return reinterpret_cast<void*>(&GameWords);
        if (auto* maker = Maker(name)) return maker;
        return g_known_icon && name == decima::kButtonIcon.name ? &g_icon_place : nullptr;
    };
    host.value = [](const char* name, double initial) -> const std::atomic<double>* {
        const auto [at, fresh] = g_numbers.try_emplace(name, initial);
        return &at->second;
    };
    host.hook = [](void* place, void* detour, void** original) {
        if (place == &g_label_place) {
            g_label = reinterpret_cast<decltype(g_label)>(detour);
            *original = reinterpret_cast<void*>(&GameLabel);
        } else if (place == reinterpret_cast<void*>(&GameWords)) {
            g_relay = reinterpret_cast<decltype(g_relay)>(detour);
            *original = place;
        } else {
            g_icon = reinterpret_cast<decltype(g_icon)>(detour);
            *original = reinterpret_cast<void*>(&GameIcon);
        }
        return true;
    };
    host.guard = [](void (*run)(void*), void* context) {
        run(context);
        return true;
    };
    host.log = [](const char*) { ++g_said; };
    return host;
}

int Drawn(const Label& label) { return static_cast<int>(static_cast<const Icon*>(label.answer) - g_icons); }

void Frame(Label& label) { Check(g_label(&label, .25f, 3) == 7, "the label's answer goes back"); }

// The button whose picture a prompt shows from its first frame on. The game laid it out before that, as it appeared.
bool g_world = false;
int Shown(int button, bool hold = false, int kind = decima::ButtonBinding::kGamepad) {
    static Label label;
    Sleep(110);  // the least time between two layouts
    if (g_world) ds2::NameWorldButtons(true, false, GetTickCount64());
    label = {.binding = {.kind = kind, .button = button}, .hold = hold};
    GameWords(&label, 3, 1);
    Frame(label);
    return Drawn(label);
}

constexpr int kL1 = 109, kL2 = 110, kR1 = 112, kR2 = 113, kStickClick = 114, kY = 115, kX = 116, kA = 117, kB = 118, kRight = 120;

}  // namespace

int main() {
    const auto host = FakeHost();
    core::Ideas::Hear(host.value);
    g_known_icon = false;
    ds2::StartPromptIcons(host);
    Check(!g_label && !g_icon && !g_relay && g_said == 1, "with one of the places unknown nothing is hooked, and the log says so");
    g_known_icon = true;
    ds2::StartPromptIcons(host);
    Check(g_numbers["prompts.own"] == 1, "our own pictures are the standard");
    g_numbers["prompts.own"] = 0;
    Check(g_label && g_icon && g_relay && g_said == 1, "both places are hooked");

    Check(Shown(kY) == kY && Shown(kA) == kA, "without the mod's layout the prompts keep the game's buttons");
    g_world = true;
    Check(Shown(kY) == kA, "a tap of the game's Y is the right A");
    Check(Shown(kY, true) == kY, "a hold of it is the left Y");
    {
        Label label{.binding = {.kind = decima::ButtonBinding::kGamepad, .button = kY}};
        Sleep(110);
        GameWords(&label, 3, 1);
        Check(Drawn(label) == kY, "the game lays a new prompt out with its own button");
        const int before = g_layouts;
        for (int i = 0; i < 20; ++i) Frame(label);
        Check(Drawn(label) == kA && g_layouts == before + 1, "one layout more puts the world's there, not one in every frame");
        ds2::NameWorldButtons(false, false, GetTickCount64());
        Sleep(110);
        Frame(label);
        Check(Drawn(label) == kY && g_layouts == before + 2, "a menu over the same prompt brings the game's back");
        for (int i = 0; i < 20; ++i) Frame(label);
        Check(g_layouts == before + 2, "and nothing is laid out again after that");
        ds2::NameWorldButtons(true, false, GetTickCount64());
        for (int i = 0; i < 20; ++i) {
            label.words = ++g_strings;  // a string that changes in every frame
            Frame(label);
        }
        Check(g_layouts <= before + 3, "a string that never rests does not lay the words out in every frame");
        ds2::NameWorldButtons(true, false, GetTickCount64());
        const int calm = g_layouts;
        for (int i = 0; i < 20; ++i) {
            g_relay(&label, 3, 1);  // the game lays them out in every frame by itself
            Check(Drawn(label) == kA, "its own layouts have the world's button at once");
            Frame(label);
        }
        Check(g_layouts == calm + 20, "and none is added to them");
        ds2::NameWorldButtons(true, false, GetTickCount64());
    }
    Check(Shown(kA) == kStickClick && Shown(kA, true) == kStickClick, "the game's A is the click of the right stick");
    Check(Shown(kRight) == kY, "the game's D-pad right is a tap of the left Y");
    Check(Shown(kY, false, decima::ButtonBinding::kOtherGamepad) == kA, "the same for the other kind of pad");
    Check(Shown(kX) == kX && Shown(kB) == kB && Shown(kB, true) == kB, "X and B are what they are");
    for (const int function : {182, 183, 184, 187}) {
        g_function = function;
        Check(Shown(kL2, true) == kL1 && Shown(kR2, true) == kR1 && Shown(kL2) == kL1, "a strap is held by the grip of its hand");
    }
    for (const int function : {178, 181, 188, 189}) {
        g_function = function;
        Check(Shown(kL2, true) == kL2 && Shown(kR2) == kR2, "and any other action keeps its trigger");
    }
    g_function = 189;
    Check(Shown(kB) == kB, "the button to break free is the right B, as the game has it");
    g_function = 178;
    Check(Shown(kY, false, 1) == kY && Shown(kY, false, 2) == kY, "a key or the mouse is not a button");

    const decima::ButtonBinding binding{.kind = decima::ButtonBinding::kGamepad, .button = kY};
    Check(g_icon(nullptr, &binding, 0, 178) == &g_icons[kY], "an icon outside a prompt, as a menu's, is left alone");
    Check(binding.button == kY, "and the game's own binding is never written");

    g_icons[kStickClick].held = 0;
    Check(Shown(kA, true) == kA && Shown(kA) == kStickClick, "a button without that picture leaves the game's own there");

    g_world = false;
    ds2::NameWorldButtons(false, false, GetTickCount64());
    Check(Shown(kY) == kY, "a menu has the pad's own layout at once");
    g_world = true;
    Check(Shown(kY) == kA, "and the world comes back");
    g_world = false;
    Sleep(400);
    Check(Shown(kY) == kY, "a session that stopped calling leaves nothing behind");

    // Our own pictures, and the number that takes them away.
    const auto ours = [](const Label& label) { return label.answer < g_icons || label.answer >= g_icons + std::size(g_icons); };
    const auto picture = [](const void* answer, std::size_t at) {
        const void* it = nullptr;
        std::memcpy(&it, static_cast<const char*>(answer) + at, sizeof it);
        return it;
    };
    Label label{.binding = {.kind = decima::ButtonBinding::kGamepad, .button = kY}};
    const auto frame = [&](bool world) {
        Sleep(110);
        ds2::NameWorldButtons(world, true, GetTickCount64());
        Frame(label);
        return ours(label);
    };
    GameWords(&label, 3, 1);
    Check(!frame(true) && Drawn(label) == kA && !g_made, "with the switch off nothing of ours is made");
    g_numbers["prompts.own"] = 1;
    Check(frame(true) && g_made == 1, "with it on the prompt on screen gets ours at once");
    const auto* in_world = picture(label.answer, 0x30);
    Check(in_world && in_world == picture(label.answer, 0x50), "where the game looks for a tap and for a hold");
    Check(frame(true) && g_made == 1, "it is made once");
    Check(frame(false) && g_made == 2 && picture(label.answer, 0x30) != in_world, "in a menu the same button is another part of the controllers");
    label.hold = 1;
    label.words = ++g_strings;
    Check(frame(false) && g_made == 3, "a hold has its own");
    Check(g_icon(nullptr, &binding, 0, 178) == &g_icons[kY], "a menu's icon stays the game's with 1");
    g_numbers["prompts.own"] = 2;
    ds2::NameWorldButtons(false, false, GetTickCount64());
    Check(g_icon(nullptr, &binding, 0, 178) == &g_icons[kY], "but not while he holds a pad in place of the controllers");
    ds2::NameWorldButtons(false, true, GetTickCount64());
    Check(g_icon(nullptr, &binding, 0, 178) != &g_icons[kY], "and is ours with 2");
    const decima::ButtonBinding other{.kind = decima::ButtonBinding::kGamepad, .button = 140}, key{.kind = 1, .button = kY};
    Check(g_icon(nullptr, &other, 0, 178) == &g_icons[140] && g_icon(nullptr, &key, 0, 178) == &g_icons[kY],
          "a button that has no picture of ours, and a key, keep the game's");
    g_room = false;
    const decima::ButtonBinding scanner{.kind = decima::ButtonBinding::kGamepad, .button = kL1};
    const int said = g_said;
    Check(g_icon(nullptr, &scanner, 0, 78) == &g_icons[kL1] && g_said == said + 1, "a card without room leaves the game's own, and the log says so");
    g_room = true;
    Check(g_icon(nullptr, &scanner, 0, 78) == &g_icons[kL1] && g_said == said + 1, "that is not tried again");
    Check(g_icon(nullptr, &binding, 0, 178) != &g_icons[kY], "and what was made stays");
    Sleep(300);
    Check(g_icon(nullptr, &binding, 0, 178) == &g_icons[kY], "without the headset every picture is the game's");
    g_numbers["prompts.own"] = 0;
    Check(!frame(true) && Drawn(label) == kY, "with the switch off the game's are back in a prompt that stands there");

    const auto report = ds2::PromptIconsJson(GetTickCount64());
    Check(report.find("\"made\": 3") != std::string::npos && report.find("\"failed\": true") != std::string::npos, report.c_str());
    Check(report.find("\"taps\": [110, 113, 115, 116, 117, 118, 120]") != std::string::npos ||
          report.find("\"taps\":[110, 113, 115, 116, 117, 118, 120]") != std::string::npos, report.c_str());
    return 0;
}
