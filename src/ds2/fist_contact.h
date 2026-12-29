// Bare fists that touch. While the player's own fist travels in a blow, the game looks for somebody to hit at that fist.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace live { struct Host; }

namespace ds2 {

struct HandsNow;
// After each update in which the tracked hands posed the player's model.
void FeelFists(std::uint64_t now, const HandsNow& hands);
bool RecentMelee(std::uint64_t now);
// "fists [left|right]" and core::kFistButton from the headset's side, on any thread, and "fists status" for a trial. It also sees "arms begin" go
// by, and finds the game's row of blows then. Where that is not as this build has it, the log says so and the blows stay
// the game's own.
bool FistCommand(const live::Host& host, const char* request, char* answer, std::size_t size);
void StopFists();
// What the live value `crate.blow` begins with: 1, or 0 with DS2VR_CRATE_BLOW=0. At 0 a blow with a crate hits as the game's animation
// does. It goes away once a hit with a crate was seen in the headset.
double CrateBlowAtFirst();
// The same for `punch.hurt_ms`: how long after the throw the end of a hit that the player took may come for a punch to wait for it. It is
// core::ThrownFist::kHurtMs, or what DS2VR_PUNCH_HURT_MS says. 0: no punch waits. HitWait() is what counts now.
double HitWaitAtFirst();
unsigned HitWait();
// The same for `punch.single`: 1, or 0 with DS2VR_PUNCH_SINGLE=0. At 0 a punch thrown while the game is in its row of blows may ask for
// the game's next blow, as before.
double SinglePunchAtFirst();
// The same for `punch.lend`: 2, or what DS2VR_PUNCH_LEND says. At 2 every fist has a blow that the game does not begin, so the player's body
// and view stay where they are. At 1, as in R41, only one thrown while a hit holds him has, and at 0 none: it waits, as in R39.
double LendsAtFirst();
// What `punch.reach_cm` begins with: how far a fist with such a blow may end from the middle of an enemy ahead of it and still hit him. The
// game's own blow steps up to him instead. 0: it hits only where it went. In the headset sessions S008 and S010 the
// fists that missed for want of that step were thrown 61 to 108 cm from him, and a stroke goes out by some 30.
inline constexpr double kReachCm = 90;
// The same for `punch.combo`, an experiment: 0, or what DS2VR_PUNCH_COMBO says. At 1 the game's row goes on after a fist that was thrown into
// it, and the third punch is its kick. At 2 also with no enemy there, for a trial.
double ComboAtFirst();
// Around the game's own answer to whether a blow may begin. `ask` always runs exactly once. While a fist is out it is not
// refused for the player's lean.
bool AskForBlow(const void* player, const std::function<bool()>& ask);

}  // namespace ds2
