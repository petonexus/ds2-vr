#include "decima/prompt_read.h"

#include <windows.h>

#include <cstddef>

#include "decima/cargo_load.h"
#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
using core::PromptButton;

// Of the pad, the words behind its keys: a byte for each key, and back from each word to its key (constructor at 0xED6AD5).
constexpr std::size_t kLabelOfKey = 0xB66BC, kKeyOfLabel = 0xB6844;
constexpr unsigned kKeys = 0x185;
constexpr std::uint8_t kNoLabel = 0xF9;

// What else the game's own profile has on these buttons on foot, and a hand never asks for: its input functions 20 by category, from
// the running game (S023/001-padcommands). A reload and a blow are the first two of B.
constexpr std::array<unsigned, 11> kOthersOnX{163, 169, 173, 194, 198, 204, 208, 209, 210, 211, 212};
constexpr std::array<unsigned, 5> kOthersOnY{162, 178, 179, 180, 203};
constexpr std::array<unsigned, 3> kOthersOnB{188, 189, 207};

std::optional<PromptButton> ButtonOf(unsigned function) {
    switch (function) {
        case 168: case 191: case 192: return PromptButton::X;
        case 181: case 331: return PromptButton::Y;
        case 190: case 193: case 332: return PromptButton::B;
        default: return {};
    }
}

// A place to use. Its own data name the function, the word and whether to hold, and the plugin (0x102D9A0) publishes them as they are.
bool Site(Address pad, const SelectedInput& input, const RideTables& tables) {
    Address resource = 0, ui = 0;
    unsigned binding = 0, style = 0, key = 0;
    std::uint8_t label = kNoLabel;
    return tables.location && input.owner_table == tables.location && input.target && ReadMemory(input.target + 0x40, resource) && resource &&
           ReadMemory(resource + 0xB0, ui) && ui && ReadMemory(ui + 0x24, binding) && binding == input.function &&
           ReadMemory(ui + 0x28, style) && style <= 1 && ReadMemory(ui + 0x2C, label) && label < kNoLabel &&
           ReadMemory(pad + kKeyOfLabel + label * std::size_t{4}, key) && key == input.key &&
           input.hold == (style == 1) && input.tap == (style == 0);
}

// Whether this is a prompt that a hand may answer. The two that no place offers have a key or two of their own, and a hold.
bool Asks(Address pad, const SelectedInput& input, const RideOffer& ride, const RideTables& tables) {
    if (input.disabled) return false;
    if (ride.ticket == input.ticket && (ride.action == RideAction::LadderTap || ride.action == RideAction::Truck || ride.action == RideAction::Motorcycle))
        return true;  // ReadRideOffer knows its owner
    if (!input.own) return false;
    switch (input.function) {
        case 168: return false;
        // The Transfer state writes key 9 and a hold of a second (0x10E14A0).
        case 181: return input.key == 9 && input.hold;
        // The states of the floating board: put in, hide and come out, each a hold of a second (0x1044FE0, 0x1126190).
        case 190: return (input.key == 0x9C || input.key == 0x156 || input.key == 0x157) && input.hold;
        default: return Site(pad, input, tables);
    }
}

// How the pad takes a press (0xEDFE10): a tap as the button comes up, a hold once it was down long enough, and a record that is
// neither as the button goes down. It decides for each function by itself, so one press can be two things.
bool AlsoFires(bool hold, const SelectedInput& other) {
    if (other.disabled) return false;
    return (!other.hold && !other.tap) || (hold ? other.hold : other.tap);
}

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}
bool Is(Address object, Address table) noexcept { return object && table && Pointer(object) == table; }

// The entry whose interface is on the screen: the first with the ordinal zero, as the game's own look-up takes it (0x15BA970).
Address LocalEntry(const PromptText& tables) noexcept {
    const auto manager = Pointer(tables.manager_slot);
    std::int32_t count = 0;
    Address list = 0;
    if (!Is(manager, tables.manager) || !ReadMemory(manager + 0x38, count) || count < 1 || count > 64 || !ReadMemory(manager + 0x40, list)) return 0;
    for (std::int32_t i = 0; i < count; ++i) {
        const auto entry = Pointer(list + static_cast<Address>(i) * sizeof(Address));
        std::int32_t ordinal = -1;
        if (!entry || !ReadMemory(entry + 0x70, ordinal)) return 0;
        if (!ordinal) return Is(entry, tables.profile) ? entry : 0;
    }
    return 0;
}

}  // namespace

std::optional<core::PromptList> ReadPrompts(std::uintptr_t player, const RideTables& tables, const MechanicsOffers& offers) noexcept {
    if (!player || !offers.pad || !offers.controller || !offers.whole) return {};
    core::PromptList list;
    if (offers.action != 1) return list;  // he does not walk
    const auto ride = ReadRideOffer(player, tables);
    std::array<const SelectedInput*, core::PromptList::kMost> asked{};
    for (const auto& input : offers.selected) {
        const auto button = input ? ButtonOf(input->function) : std::nullopt;
        if (!button || !Asks(offers.pad, *input, ride, tables)) continue;
        if (list.count == core::PromptList::kMost) return {};
        asked[list.count] = &*input;
        list.Add({input->function, input->key, *button, input->hold, true});
    }
    if (!list.count) return list;

    // What else hangs on each button now, also what is no prompt for a hand.
    std::array<std::array<std::optional<SelectedInput>, kOthersOnX.size()>, 3> others{};
    bool steady = true;
    const auto look = [&](PromptButton button, const auto& functions) {
        for (std::size_t i = 0; i < functions.size(); ++i)
            others[static_cast<std::size_t>(button)][i] = ReadInput(player, offers.pad, offers.controller, functions[i], steady);
    };
    look(PromptButton::X, kOthersOnX);
    look(PromptButton::Y, kOthersOnY);
    look(PromptButton::B, kOthersOnB);
    if (!steady) return {};
    for (std::size_t i = 0; i < list.count; ++i) {
        auto& prompt = list.items[i];
        for (std::size_t k = 0; k < list.count; ++k)
            if (k != i && list.items[k].button == prompt.button && AlsoFires(prompt.hold, *asked[k])) prompt.ready = false;
        if (ride.ticket == asked[i]->ticket && prompt.button == PromptButton::X) continue;
        for (const auto& other : others[static_cast<std::size_t>(prompt.button)])
            if (other && AlsoFires(prompt.hold, *other)) prompt.ready = false;
        // One of the three on this button that a hand does not know.
        for (const auto& other : offers.selected)
            if (other && &*other != asked[i] && ButtonOf(other->function) == prompt.button && AlsoFires(prompt.hold, *other)) prompt.ready = false;
    }
    return list;
}

std::optional<PromptText> ResolvePromptText() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto load = ResolveCargoLoadTables();
    const auto text = ResolvePieceText();
    if (!load || !text || !IsPrimaryTable(base + 0x332A250, base + 0x44250C0, 0xC8) ||
        !IsPrimaryTable(base + 0x32DA7D0, base + 0x43D14B0, 0x7E8)) return {};
    return PromptText{load->manager_slot, load->manager, load->profile, base + 0x332A250, base + 0x32DA7D0, text};
}

std::array<char, 64> ReadPromptName(std::uintptr_t pad, unsigned key, const PromptText& tables) noexcept {
    std::array<char, 64> name{};
    std::uint8_t label = kNoLabel;
    if (!pad || key >= kKeys || !ReadMemory(pad + kLabelOfKey + key, label) || label >= kNoLabel) return name;
    const auto next = [](Address object, std::size_t offset) { return object ? Pointer(object + offset) : 0; };
    const auto hud = next(next(next(LocalEntry(tables), 0xC8), 0x8F0), 0x340);
    const auto words = Is(hud, tables.hud) ? next(hud, 0x60) : 0;
    if (Is(words, tables.words)) ReadText(next(words, 0x20 + label * std::size_t{8}), tables.text, name);
    return name;
}

}  // namespace decima
