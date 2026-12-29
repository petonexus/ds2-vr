// NVIDIA Reflex rests while frames are made between two pairs, by the mod or by OFXR. It lets the game begin a frame only when the card has
// hardly any work left, and here the card also draws the headset's own frames: with the mod's it stood still for 10 ms of a pair that was short
// of time. The pair clock holds the pace instead. The game by itself keeps no more than one pair waiting at a full card (S064, trial 007).
#pragma once

#include "core/live.h"
#include "decima/reflex.h"

namespace ds2 {

void WantReflex(bool wanted);             // by each session that opens, before its first pair: whether frames are made in between
// Until it is hooked, and only while a session wants it. `find` is Streamline's own when it is null; a game without Streamline has nothing to rest.
void HookReflex(const live::Host& host, decima::reflex::FeatureFunction* find = nullptr);
void RestReflex(bool rest);               // off, or as the game last asked for it. For every frame: only a change reaches the driver
void GiveBackReflex();                    // the session ends or failed: one more try, if the driver did not take it
void ForgetReflex();                      // the mod goes: the same, and it has to be hooked anew
// In a menu, a scene or a loading screen there is no pair to hold back, nor when the mod has nothing to make frames from.
constexpr bool ReflexRests(bool idle, bool shown, bool flat) { return !idle && shown && !flat; }
const char* ReflexState();                // whose the pace is, for the report

}  // namespace ds2
