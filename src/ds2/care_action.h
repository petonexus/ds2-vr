// The care action of the pod in the first person that the mod asks for: the game offers it again while the hands ask for it, and
// the player's view stays the mod's own while it runs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/care.h"

namespace live { struct Host; }

namespace ds2 {

void StartCare(const live::Host& host);
const std::optional<decima::CareTables>& GameCare();  // nothing in another build of the game
void SayCare(const char* line);  // into the log
// On the game's thread, before and after its first-person module chose the camera. `ours` is whether the mod has the view.
void BeforeCareChoice(void* module, bool ours) noexcept;
void AfterCareChoice(void* module, bool ours) noexcept;
// On the game's thread. Takes the camera's turn to the pod back, and lets the action go on to the rocking, for which the game
// waits until its camera looks down. Before the update of the player's camera while the mod has the view.
void BeforeCareCamera(void* mode, const void* player) noexcept;
// "care ask" from the hands, once per frame while they hold the pod: the offer lasts a moment longer than the last one.
// "care status" says the same and asks for nothing. "care leave" ends an action that does not take the game's own button.
bool CareCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
