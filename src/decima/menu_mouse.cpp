#include "decima/menu_mouse.h"

#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kSample = 0x68, kSamples = 8, kStride = 0x20, kPresent = 0x6C;  // of the mouse: which of two samples is new

// What an instruction of seven bytes refers to, when it begins as it should.
Address Target(const void* function, std::size_t at, std::array<std::uint8_t, 3> begins) noexcept {
    std::array<std::uint8_t, 7> code{};
    const auto from = reinterpret_cast<Address>(function) + at;
    if (!function || !ReadMemory(from, code) || std::memcmp(code.data(), begins.data(), begins.size())) return 0;
    std::int32_t offset = 0;
    std::memcpy(&offset, code.data() + begins.size(), sizeof offset);
    return from + code.size() + offset;
}

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}

// The menus ask a small function for their mouse. It only hands out a pointer, so that pointer is read and nothing is called.
Address Mouse(const MenuMousePlaces& places) noexcept {
    const auto menus = Pointer(places.pages);
    const auto system = menus ? Pointer(menus + 0xB8) : 0, own = system ? Pointer(system + 0x10) : 0;
    const auto asks = own ? Pointer(own + 0x18) : 0;
    return Pointer(Target(reinterpret_cast<const void*>(asks), 0, {0x48, 0x8B, 0x05}));
}

Address Sample(Address mouse) noexcept {
    std::uint8_t which = 0;
    return mouse && ReadMemory(mouse + kSample, which) && which <= 1 ? mouse + kSamples + which * kStride : 0;
}

void Write(Address at, const auto& value) noexcept { std::memcpy(reinterpret_cast<void*>(at), &value, sizeof value); }

}  // namespace

std::optional<MenuMousePlaces> ResolveMenuMouse(const void* test, const void* hover) noexcept {
    const MenuMousePlaces places{Target(test, 0x8C, {0x48, 0x8B, 0x05}), Target(test, 0xDD, {0x48, 0x8B, 0x0D}),
                                 Target(hover, 0x253, {0x44, 0x38, 0x35}), Target(hover, 0x32, {0x44, 0x38, 0x35})};
    if (!places.pages || !places.input || !places.mouse_used || !places.pad_used) return {};
    return places;
}

std::optional<MenuMouse> ReadMenuMouse(const MenuMousePlaces& places) noexcept {
    MenuMouse seen;
    const auto mouse = Mouse(places), sample = Sample(mouse), input = Pointer(places.input), menus = Pointer(places.pages);
    const auto page = menus ? Pointer(menus + 0xA0) : 0;
    std::uint8_t present = 0, mouse_used = 0, pad_used = 0;
    if (!sample || !input || !page || !ReadMemory(sample, seen.at) || !ReadMemory(mouse + kPresent, present) ||
        !ReadMemory(places.mouse_used, mouse_used) || !ReadMemory(places.pad_used, pad_used) || !ReadMemory(input + 0x10, seen.window) ||
        !ReadMemory(page + 0x30, seen.over) || seen.over < 0 || seen.over > 4096) return {};
    seen.present = present != 0, seen.mouse_used = mouse_used != 0, seen.pad_used = pad_used != 0;
    if (seen.over) seen.first = static_cast<std::uint32_t>(Pointer(Pointer(page + 0x38)));
    return seen;
}

MenuPointer::MenuPointer(const MenuMousePlaces& places, std::array<std::int32_t, 2> at) noexcept : places_(places) {
    const auto mouse = Mouse(places), sample = Sample(mouse);
    if (!sample || !ReadMemory(sample, before_.at) || !ReadMemory(mouse + kPresent, before_.present) ||
        !ReadMemory(places.mouse_used, before_.mouse_used) || !ReadMemory(places.pad_used, before_.pad_used)) return;
    mouse_ = mouse, sample_ = sample;
    Put({at, 1, 1, 0});
}

MenuPointer::~MenuPointer() {
    if (mouse_) Put(before_);
}

void MenuPointer::Put(const State& state) const noexcept {
    Write(sample_, state.at);
    Write(mouse_ + kPresent, state.present);
    Write(places_.mouse_used, state.mouse_used);
    Write(places_.pad_used, state.pad_used);
}

}  // namespace decima
