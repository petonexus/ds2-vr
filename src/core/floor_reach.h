// The player's own floor under the hands. The view stands higher over the game's ground than the player's eyes over the real
// floor: the height that the panel adds, and what the character is taller. So a hand laid on the real floor hung that much in
// the air, and passed over every case that lay on the ground (issue 70).
//
//   - Near the floor the hand goes down by that much, and more of it the nearer it is. From the hip up nothing changes.
//   - Check that a grip near the tracked floor can reach a low object even when the game camera is higher than eye level.
#pragma once

#include <algorithm>

namespace core {

inline constexpr float kFloorReach = .80f;  // from this height over the real floor up a hand never moves

// Metres that a hand goes down. `hand` is its height over the real floor, `eyes` that of the player's standing eyes over it,
// and `view` that of the same eyes over the game's ground.
inline float FloorDrop(float hand, float eyes, float view) {
    constexpr float kFull = .15f, kNone = kFloorReach;  // of the hand, over the real floor
    constexpr float kPalm = .05f, kMost = .40f;        // a palm on the floor is this thick, and a seated player keeps the rest
    constexpr float kLowestEyes = .9f, kTallest = 2.3f;  // outside this the headset's floor is not known
    if (!(eyes >= kLowestEyes && eyes <= kTallest) || !(view > 0) || !(hand < kNone)) return 0;
    const float raised = std::clamp(view - eyes - kPalm, 0.f, kMost);
    const float part = std::clamp((kNone - hand) / (kNone - kFull), 0.f, 1.f);
    return raised * part * part * (3 - 2 * part);
}

}  // namespace core
