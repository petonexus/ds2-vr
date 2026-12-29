// The picture of a button beside one of the game's prompts.
//
// The pad operator names an action for each prompt (EDSFunction). Its words hold a tag for the action, and the button's picture,
// in the player's own kind of pad, is looked up while those words are laid out: once, when they change, not in every frame.
#pragma once

#include <cstddef>
#include <cstdint>

#include "decima/signatures.h"

namespace decima {

// One label of the action prompts, in each frame and in every state of it: waiting, confirmed or refused.
using PromptLabel = std::uintptr_t(void* label, float seconds, int place);
inline constexpr Signature kPromptLabel{
    "DSUIActionIconInstance frame of a prompt", "40 53 57 48 81 EC 88 00 00 00 C5 F8 29 74 24 70 48 8B D9 49 63 F8"};

// Lays the words of a label out if they changed, or always with `again`, as the game does when another pad is plugged in.
using PromptWords = void(void* label, int place, std::uint8_t again);
inline constexpr Signature kPromptWords{
    "DSUIActionIconInstance words of a prompt",
    "48 89 5C 24 20 57 41 56 41 57 48 83 EC 20 41 0F B6 F8 4C 8B F9 44 8B C2 48 8D 54 24 40"};
inline constexpr std::size_t kPromptWordsShown = 0x408;  // of a label: the string on it. A new one for each change
inline constexpr int kPromptPlaces = 8;

// The pictures of the button in `binding`, or null. `hold` is EDSUIKeyHelpIconInputStyle. The answer is an object of the running game,
// 0x58 bytes, made from a DSUIInputIconResource. All three callers read one thing of it: the UITexture at `PictureAt(hold)`. Every
// place of the interface that draws a button for an action comes through here: prompts, menus, help lines, the wheels and the map.
using ButtonIcon = const void*(void* icons, const void* binding, std::uint8_t hold, int function);
inline constexpr Signature kButtonIcon{
    "DSUIKeyHelpIconController icon of a binding", "48 89 5C 24 18 48 89 6C 24 20 56 57 41 57 48 83 EC 20 44 8B 52 04"};

// EDeviceFunction, of a gamepad under its Xbox names.
enum class PadButton : int {
    LeftShoulder = 109, LeftTrigger = 110, LeftStick = 111, RightShoulder = 112, RightTrigger = 113, RightStick = 114,
    Y = 115, X = 116, A = 117, B = 118, Left = 119, Right = 120, Up = 121, Down = 122, Start = 123,
    View = 124,  // the pad of a DualSense, whole. Its left and right half, 125 and 126, are the same button here
};
inline constexpr int kLastView = 126;

// What the player would do with the button (EDSFunction), as far as its picture depends on it. The buttons that the game gives to each
// were read in the running game (run S023, trial 001).
enum class PromptFunction : int {
    Sensor = 165, Shout = 166, Like = 167, RideAndGetOff = 168, Fire = 177, Pickup = 178, Transfer = 181, Reload = 188, Melee = 189,
    Access = 191, Action = 192, BreathStop = 195, SwitchCamera = 213, ZoomIn = 214, ZoomInByScope = 215, FirstPersonView = 216,
    Wheelie = 239,
};
inline constexpr int kFirstListArrow = 58, kLastListArrow = 61;  // up, down, left and right in the lists of the menus

// The actions of the hands (EDSFunction) that a prompt can ask for by a trigger: the left and right side action, which is a strap
// or the piece in that hand, and the same for grabbing and bracing.
inline constexpr int kFirstSideAction = 182, kLastSideAction = 187;

struct ButtonBinding {
    static constexpr int kGamepad = 3, kOtherGamepad = 4;  // the first is what the game asks for with an XInput pad
    std::uint32_t first;
    int kind;
    std::uint32_t middle[3];
    int button;
};
static_assert(sizeof(ButtonBinding) == 0x18 && offsetof(ButtonBinding, button) == 0x14);

constexpr std::size_t PictureAt(std::uint8_t hold) { return 0x30 + hold * std::size_t{0x20}; }

// An answer of our own to the callers of `ButtonIcon`, with the same UITexture for a tap and a hold.
struct OwnIcon {
    std::uint8_t head[PictureAt(0)]{};
    const void* tap = nullptr;
    std::uint8_t between[PictureAt(1) - PictureAt(0) - sizeof(void*)]{};
    const void* held = nullptr;
};
static_assert(sizeof(OwnIcon) == 0x58 && offsetof(OwnIcon, tap) == PictureAt(0) && offsetof(OwnIcon, held) == PictureAt(1));

// Whether the picture that the caller takes next is there.
bool HasButtonPicture(const void* icon, std::uint8_t hold) noexcept;

}  // namespace decima
