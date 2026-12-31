// Where the models of the player's long guns mark the left hand: the helper HLP_LeftHand of each skeleton, read from the game's
// files on 2026-12-22. Metres in the gun's own axes, whose origin lies just ahead of the trigger: X right, Y along the barrel, Z up.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/arm_ik.h"

namespace decima {

// The fitted shotgun magazine is behind the shooting grip. All thirteen variants share this mount.
constexpr bool RearMagazine(std::uint16_t gun) noexcept {
    return (gun >= 28 && gun <= 35) || gun == 147 || gun == 148 || gun == 155 || gun == 156 || gun == 225;
}

enum class GunHandle : std::uint8_t {
    ForeEnd,  // the palm lies under it
    Upright,  // a handle that a fist closes around from its side
    Pistol    // none: the left hand wraps the right one
};
struct HandMark {
    core::Vec3 at;
    GunHandle handle;
};

// Nothing for a gun whose model marks no place and that is not known to be held as a pistol, nor for the heavy machine gun,
// which hangs from the right fist in other axes.
constexpr std::optional<HandMark> LeftHandMark(std::uint16_t gun) noexcept {
    struct Row { std::uint16_t first, last; HandMark mark; };
    constexpr std::array rows{
        Row{10, 18, {{0, .199f, .038f}, GunHandle::ForeEnd}},        // assault rifle, first model
        Row{19, 23, {{0, .187f, .011f}, GunHandle::ForeEnd}},        // and second
        Row{24, 25, {{0, .240f, 0}, GunHandle::ForeEnd}},            // sniper rifles
        Row{26, 27, {{-.010f, .274f, .017f}, GunHandle::ForeEnd}},
        Row{28, 35, {{0, .110f, .015f}, GunHandle::ForeEnd}},        // shotguns
        Row{36, 38, {{0, .187f, -.009f}, GunHandle::ForeEnd}},
        Row{44, 47, {{0, .307f, .045f}, GunHandle::ForeEnd}},        // light machine guns
        Row{48, 49, {{0, .290f, .045f}, GunHandle::ForeEnd}},
        Row{55, 56, {{0, .097f, -.002f}, GunHandle::ForeEnd}},       // bola gun
        Row{59, 59, {{0, .050f, -.010f}, GunHandle::ForeEnd}},       // maser gun
        Row{60, 63, {{-.101f, .285f, -.030f}, GunHandle::Upright}},  // grenade launchers
        Row{64, 64, {{-.040f, .160f, -.050f}, GunHandle::Upright}},
        Row{65, 65, {{0, .085f, .011f}, GunHandle::ForeEnd}},
        Row{66, 66, {{}, GunHandle::Pistol}},
        Row{67, 67, {{-.101f, .285f, -.030f}, GunHandle::Upright}},
        Row{68, 69, {{-.067f, .092f, -.114f}, GunHandle::Upright}},  // rocket launchers
        Row{70, 71, {{-.040f, .240f, -.160f}, GunHandle::Upright}},
        Row{72, 73, {{-.067f, .092f, -.114f}, GunHandle::Upright}},  // missile launchers
        Row{74, 75, {{-.040f, .240f, -.160f}, GunHandle::Upright}},
        // Guns taken from others: models of their own, with the marks of the player's.
        Row{145, 146, {{0, .199f, .038f}, GunHandle::ForeEnd}},      // assault rifle, first model
        Row{147, 148, {{0, .110f, .015f}, GunHandle::ForeEnd}},      // shotgun
        Row{150, 150, {{-.101f, .285f, -.030f}, GunHandle::Upright}},
        Row{151, 152, {{0, .199f, .038f}, GunHandle::ForeEnd}},
        Row{153, 154, {{0, .187f, .011f}, GunHandle::ForeEnd}},      // assault rifle, second model
        Row{155, 156, {{0, .110f, .015f}, GunHandle::ForeEnd}},
        Row{157, 158, {{0, .307f, .045f}, GunHandle::ForeEnd}},      // light machine gun
        Row{160, 160, {{-.101f, .285f, -.030f}, GunHandle::Upright}},
        Row{224, 224, {{0, .199f, .038f}, GunHandle::ForeEnd}},
        Row{225, 225, {{0, .110f, .015f}, GunHandle::ForeEnd}},
    };
    for (const auto& row : rows) if (gun >= row.first && gun <= row.last) return row.mark;
    return {};
}

// How far ahead of the right grip a sight on top of a long gun ends, for the guns that keep one while the hands aim (the others lose
// theirs, see gun_sights.h). The same files and axes: the end along the barrel and 8 cm, as the grips stand to that origin. Zero for
// a gun with nothing on top. The scope of 24 is a part of its body and its end is not known, so nothing goes on top there.
constexpr float SightAhead(std::uint16_t gun) noexcept {
    switch (gun) {
        case 14: case 17: return .36f;
        case 24: return 1;
        case 26: case 27: return .24f;
        case 28: case 31: case 34: return .30f;
        case 36: return .26f;
        case 44: return .60f;
        case 48: case 49: return .35f;
        default: return 0;
    }
}

// From the axes of the right grip to those of the gun: the inverse of what ModelHold does with a mark, fitted there.
constexpr core::Vec3 InGun(core::Vec3 grip) noexcept { return {grip.x + .01f, -grip.y - .08f, -grip.z + .015f}; }

// The bones' boxes of the launcher with four tubes together, read from the game's files on 2026-12-23. It lies on the right
// shoulder, and its sight hangs on its left side, .10 to .22 from the middle and .06 to .25 up, where the right eye then is.
struct GunBox {
    core::Vec3 low, high;
};
constexpr std::optional<GunBox> ShoulderBox(std::uint16_t gun) noexcept {
    if (gun != 68 && gun != 69 && gun != 72 && gun != 73) return {};
    return GunBox{{-.12f, -.38f, -.19f}, {.12f, .28f, .39f}};
}

}  // namespace decima
