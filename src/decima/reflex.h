// NVIDIA Reflex as the game asks for it through Streamline 2.x: the layouts of sl.h and sl_reflex.h. DS2 1.10.89.0.
#pragma once

#include <guiddef.h>

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::reflex {

inline constexpr std::uint32_t kFeature = 3;
inline constexpr std::uint32_t kOff = 0, kOn = 1, kBoost = 2;

struct Options {
    void* next = nullptr;
    GUID type{0xf03af81a, 0x6d0b, 0x4902, {0xa6, 0x51, 0xc4, 0x96, 0x5e, 0x21, 0x54, 0x34}};
    std::size_t version = 1;
    std::uint32_t mode = kOn;
    std::uint32_t limit_us = 0;
    bool markers = false;
    std::uint16_t key = 0;
    std::uint32_t thread = 0;
};
static_assert(offsetof(Options, mode) == 0x20 && sizeof(Options) == 0x30);

using SetOptions = std::int32_t(const Options*);                                                     // slReflexSetOptions
using FeatureFunction = std::int32_t(std::uint32_t feature, const char* name, void*& function);  // slGetFeatureFunction

// Sixteen bytes long at the match: its load at +9 gives the game's low latency modes, whose part for Reflex (+0x10) keeps the options as
// the game sent them last (+8). The game sends them once at the start, and after that only when the player changes an option for them.
inline constexpr Signature kModesLoad{
    "Low latency modes, first apply", "80 BE 05 08 00 00 00 74 10 48 8B 0D ?? ?? ?? ?? 48 8B 01 49 8B D6 FF 50 58"};
std::optional<Options> GamesOwn(const void* load) noexcept;

}  // namespace decima::reflex
