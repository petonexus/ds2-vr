// Turns the game's own camera to where the player looks, so the body turns with them and walking goes there.
#pragma once

#include <cstdint>
#include <optional>

#include "core/live.h"
#include "core/frame_heads.h"
#include "core/screen.h"
#include "decima/arm_pose.h"
#include "decima/view_source.h"
#include "ds2/rest_head.h"

namespace ds2 {

void StartSteering(const live::Host& host, bool (*controls_available)());
void StopSteering();
class SteadyCamera;
// Apply the posture of the local camera to a verified native view and its tracked head.
decima::ViewFrustum FollowLocalCamera(SteadyCamera& steady, const decima::ViewFrustum& camera, const core::Pose& head,
                                     float turned, std::uint64_t stream);
// The picture's light, less while that camera comes round to the truck's front in the dark (ds2/cab_turn.h). Any thread.
core::Fade::Shown InCabTurn(core::Fade::Shown shown);
// Whether the game's camera goes where the player looks right now. On a vehicle, a ladder or in a scene it goes its own way.
bool Steered(std::uint64_t now);
// The same within the last second: one slow frame, or the headset's thread standing still, is no end of it.
bool SteeredLately(std::uint64_t now);
enum class CameraUse;
CameraUse CurrentCameraUse();
bool OutOfBody();  // on the way back after a death (issue 114)
// Whether the picture is in the player's hands, by the game's menus and states and by what the camera is used for: in play, and out of
// his body until he has chosen the way back.
bool InHisHands(const void* menu_ui, const void* menu_update);
bool CarriesScope();  // the player's own view, with a gun that has a scope in the hand
CameraUse LensUse();  // the same, and whether the player's own view may take the lens of a gun's scope: ds2/scope_gate.h
// Whether the game shows the world through another camera than the player's, as a cutscene does.
bool AnotherCamera();
struct FightingReport {
    const void* player = nullptr;
    std::uint64_t count = 0, tick = 0;
    std::uint8_t request = 0;
};
std::optional<FightingReport> FightingRequests();
// Whether the game's own first person has its set for a walker. On the floating carrier and with the breath held it still has;
// a scope, a vehicle, the board and a scene have others.
bool WalkersView();
// A confirmed ordinary on-foot view, and the player it belongs to.
const void* RestPlayer(std::uint64_t now);
// The same for a wheel that is open, within core::kWheelWaitsMs: one slow frame of the game is no end of it, nor is a stumble
// (decima::KeepsWheel).
const void* RestPlayerLately(std::uint64_t now);
// The same, also while the player strikes, picks something up, steps up, is hit or holds the pod.
const void* FootPlayer(std::uint64_t now);
// Publish one deliberate, recent turn measured from real XR poses, or clear it on loss of that context.
void PublishRoomReference(std::uint64_t epoch);
void NoteRestHead(const void* player, std::uint64_t at);
// The local bike or truck camera set, or zero. It outlives a slow frame.
inline constexpr std::uint64_t kRideLastsMs = 500;
unsigned RideCamera();
// A recent first-person coffin board view belonging to this rider.
bool RidingBoard(std::uintptr_t player);
// A continuous run of local board camera updates. A remount by the same player is a new visit.
struct BoardVisit {
    const void* player = nullptr;
    std::uint64_t at = 0, number = 0;
    std::uint64_t Current(const void* owner, std::uint64_t now) const {
        return owner && player == owner && now >= at && now - at <= 100 ? number : 0;
    }
    void Observe(const void* rider, std::uint64_t now) {
        if (rider && !Current(rider, now)) ++number;
        player = rider;
        at = now;
    }
};
std::uint64_t CurrentBoardVisit();
struct BoardCameraReturn {
    const void* player = nullptr;
    std::uint64_t exit = 0, returned = 0;
};
BoardCameraReturn RecentBoardReturn(std::uint64_t now);
void CancelBoardReturn();
core::PictureHead BoardPictureHead(core::PictureHead head, bool stereo, const decima::ViewFrustum* frustum);
// A recent camera that positively identifies this rider as driving a wheeled vehicle.
bool RidingWheeledVehicle(std::uintptr_t player);
// The player's body in the world at this moment. From any thread.
std::optional<decima::BodyFrame> PlayerBody();
// The player's entity whose camera the game last updated, or null. From any thread.
const void* PlayerEntity();

}  // namespace ds2
