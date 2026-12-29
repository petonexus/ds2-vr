#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

#include "core/live.h"
#include "decima/camera_look.h"
#include "ds2/direction_check.h"

namespace ds2 {

void StartBoardSelection(const live::Host& host, std::uintptr_t first_person, const std::atomic<std::uint64_t>& room,
                         bool (*controls_available)());
void StopBoardSelection();
// Whether the mod has the view and the controls of the player in the world.
bool ControlsAvailable();
void NoteBoardRide(const void* mode, const void* player, std::uint64_t visit, std::uint64_t now);
void NoteNativeBoardExit(const void* player, std::uint64_t room, std::uint64_t now);
// The cut-in that the game asks for as its driver gets off this truck, or jumps off it under way, stays out, so that the player's
// own view goes on. This says why the game gets it all the same, or null.
const char* KeepsExitClip(const void* service, const void* vehicle, bool jump, std::uint64_t now);
struct BoardCameraUpdate {
    bool release = false;  // the attempted selection did not keep a verified camera
    bool steered = false;  // this first walking update received the tracked look
};
// Runs the native update once.
BoardCameraUpdate RunBoardSelection(live::Original<decima::CameraModeUpdate>& original, void* mode, float seconds,
                                    const std::atomic<std::uint64_t>& room, std::uint64_t now,
                                    std::optional<decima::CameraLook> look);
void CancelBoardSelection();
std::string BoardSelectionReport();
// What the headset report says of the player's directions: walking since the last board exit, riding the board, and in the cab.
void NoteWalkDirection(const DirectionSample& now);
void NoteBoardDirection(const DirectionSample& now);
void NoteCab(bool entered, const std::optional<CabEyes>& cab, float heading);
// The hand holds the lever: metres that the glove was drawn away from it, or nothing when its place was not known.
void NoteLever(std::optional<float> missed, float joint_apart);

}  // namespace ds2
