// The head that a scene seen all around him is drawn with.
#pragma once

#include "core/screen.h"
#include "ds2/scene_show.h"
#include "xr/convert.h"
#include "xr/session.h"

namespace ds2 {

// The eyes that the headset is told of when it shows this picture (`Sent`). While something makes pictures in between these look ahead of
// the head of now, by some 65 ms with the mod's own. Drawn with the head of now, the whole scene swayed with every turn: 4 degrees at
// 60 degrees a second (his test of 25 December 2026, 56:56 and 57:46).
inline SceneHead HeadOfScene(const xr::StereoFrame& frame, const core::Pose& screen) {
    const auto from = frame.DrawnFrom();
    return {frame.view_serial, core::HeadBefore(screen, core::kScreenAway, core::HeadFromEyes({xr::ToCore(from[0]), xr::ToCore(from[1])}))};
}

}  // namespace ds2
