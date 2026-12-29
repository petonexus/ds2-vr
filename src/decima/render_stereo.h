#pragma once

#include "decima/render_settings_lease.h"

namespace decima {

// Called only inside the verified native SourceSetConsumer route. A true request is the host's explicit approval.
// False requests release in that callback. Each true request renews the lease for half a second. A held true
// request cannot reactivate an expired or cancelled lease. `eye_scale` is the part of its size at which a pair that goes
// through DLSS is drawn (SnapEyeScale). Another one than in the call before holds from the game's next frame on: the game takes its
// rectangle out of targets of the full size anew for every frame. A pair that does not use DLSS ignores it.
bool StereoFrame(void* renderer, bool request_pair, float eye_scale);
bool RendererBusy() noexcept;
RenderLeaseState RendererRestoration() noexcept;

}  // namespace decima
