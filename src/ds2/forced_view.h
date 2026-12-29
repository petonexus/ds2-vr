// Keeps the game's own prompts and notices, and at the player's ear its markers and compass, in the first person that the mod asks for.
#pragma once

#include <cstdint>

#include "core/interface_over.h"
#include "core/live.h"
#include "decima/forced_interface.h"
#include "ds2/marks_camera.h"

namespace ds2 {

// From then on the game does not offer its zoom while the mod has the first person.
void StartForcedView(const live::Host& host);
// On the game's thread, after its first-person module chose the interface. `ours` is false while the mod does not have the view, and
// while its own panel is open. The player's room keeps its interface then: AskForRoom alone says whether it is there.
void UncoverInterface(bool ours) noexcept;
// While a place of the player's room is shown in first person the game's whole interface for it is there. It stays until it is taken back.
void AskForRoom(bool shown) noexcept;
// A scan leaves the previous compass to expire. The driver's display replaces it right away, keeping native world markers.
enum class CompassRequest { Keep, Native, Driver };
void AskForMarks(std::uint64_t now, CompassRequest compass) noexcept;
// The same for the notices, which the game would otherwise keep in line for as long as the first person lasts.
void AskForNotices(std::uint64_t now) noexcept;
// Remembers it for the newest frame. On the game's thread.
void NoteMarksCamera(std::uint64_t now) noexcept;
// Where the camera of the markings looked in the frame that was drawn from the head with this serial. Only while they are
// asked for, in the player's room, and on the way back to his body.
std::optional<MarksCamera> CameraOfMarks(std::uint64_t head, std::uint64_t now) noexcept;
// What the game's thread found the last time. Nothing when that is not recent.
decima::ForcedView LastForcedView(std::uint64_t now) noexcept;

}  // namespace ds2
