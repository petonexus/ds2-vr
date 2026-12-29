// Keeps the game's screen passes inside their own eye while two views share one target.
#pragma once

#include <atomic>

#include "core/live.h"

namespace decima { struct EyeRecordBuilders; struct ViewFrustum; }

namespace ds2 {

struct EyeLens;
// For what the game does with its own single view before the eyes of the frame exist: that view, just built.
void TrackSurfaceSelectors(const void* record, const decima::ViewFrustum& head, const EyeLens& lens, const decima::EyeRecordBuilders& builders);

// Hooks every pass, or says why the eyes would not match. They change nothing while `pair_active` is false.
const char* HookEyeTiles(const live::Host& host, const std::atomic<bool>& pair_active);
void ForgetEyeTiles();  // the host has removed the hooks

}  // namespace ds2
