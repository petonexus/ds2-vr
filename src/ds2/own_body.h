// Where his body and hands are in the picture of an eye, and how they went since the pair before, for the mod's own made pictures
// (ds2/own_frames.h).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/made_frame.h"
#include "ds2/arm_torso.h"
#include "ds2/own_frames.h"
#include "ds2/player_fit.h"
#include "ds2/scene_show.h"
#include "render/frame_warp.h"
#include "xr/convert.h"

namespace ds2 {

inline core::UpperBody BodyOf(const std::array<XrPosef, 2>& eyes, const core::Quat& look, const core::Grips& grips = {}) {
    return core::BodyUnder(xr::ToCore(eyes[0]), xr::ToCore(eyes[1]), look, grips, kNeckFromEyes,
                           kShouldersUnderNeck + PlayerFit().Get(core::FitKey::ShouldersLower) / 100);
}
// A way in the room as an eye that looks so sees it: to the right, up and back.
inline std::array<float, 3> InView(const core::Quat& look, const core::Vec3& way) {
    const auto seen = core::Rotate(core::Conjugate(look), way);
    return {seen.x, seen.y, seen.z};
}
inline render::WarpBody BodyIn(const core::Pose& eye, const core::UpperBody& body, const core::Vec3& neck_before, const std::array<bool, 2>& carries) {
    const auto at = [&](const core::Vec3& place) { return InView(eye.orientation, place - eye.position); };
    return {{at(body.hands[0]), at(body.hands[1])}, at(body.chest), InView(eye.orientation, {0, 1, 0}), InView(eye.orientation, body.neck - neck_before), carries};
}
// How his hands went since the pair before. They are known without his body, whose `up` then stays 0.
inline void HandsWent(render::WarpBody& body, const core::Pose& eye, const core::Pose& eye_before, const core::Grips& grips, const core::Grips& before) {
    for (std::size_t hand = 0; hand < 2; ++hand) {
        if (!grips[hand] || !before[hand]) continue;
        const auto went = core::WayOfHand(eye, eye_before, *grips[hand], *before[hand]);
        body.hands[hand] = InView(eye.orientation, grips[hand]->position - eye.position);
        body.hands_way[hand] = {went.way.x, went.way.y, went.way.z}, body.hands_turn[hand] = {went.turn.x, went.turn.y, went.turn.z};
        body.fingers[hand] = {went.fingers.x, went.fingers.y, went.fingers.z};
    }
}
// `along`: the picture goes the way of his head, which his body does not go. `hands`: what turns with a hand goes the hand's own way.
// `lease`: of the pair's head. In a scene seen all around him whoever stands near is somebody else and goes as the game moves them, so nothing is his.
inline render::WarpBody BodyOfPair(const OwnFrames::Head& head, const OwnFrames::Head& before, std::size_t eye, std::uint64_t lease, bool along, bool hands) {
    if (lease == SceneHead::kLease) return {};
    const auto now = xr::ToCore(head.poses[eye]), then = xr::ToCore(before.poses[eye]);
    render::WarpBody body;
    if (along) body = BodyIn(now, BodyOf(head.poses, head.look, head.grips), BodyOf(before.poses, before.look).neck, head.carries);
    if (hands) HandsWent(body, now, then, head.grips, before.grips);
    return body;
}

}  // namespace ds2
