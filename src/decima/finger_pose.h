// How the fingers of the player's skeleton bend.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "core/hand_curl.h"
#include "core/pose.h"

namespace decima {

enum Finger : std::size_t { kThumb, kIndexFinger, kMiddleFinger, kRingFinger, kLittleFinger, kFingers };

// One value for each of the three joints of each finger, from the hand to the tip.
template <typename T>
using PerFingerJoint = std::array<std::array<T, 3>, kFingers>;

// The place of a joint in PerFingerJoint as finger * 3 + joint, or -1. `part` is its name in lower-case letters and
// digits, without the side: "041index".
int FingerRole(std::string_view part) noexcept;

// The orientation of each finger joint from its parent. Both hands take the same numbers: the skeleton is mirrored.
PerFingerJoint<core::Quat> FingersAt(const core::HandCurl& curl) noexcept;

}  // namespace decima
