// `scene`: what the game shows on the big screen, and both eyes from its own camera there. A development command, for the trial
// `scenepair` (tools/scene_pair_trial.py).
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "core/live.h"
#include "decima/menu.h"
#include "decima/scene_camera.h"
#include "ds2/view_probe.h"

namespace ds2 {

// "off", "warming", "drawing", "restoring" while the renderer goes back to the game's picture, or "ended: why". One that ran its time
// or was stopped is "off".
std::string ScenePairWord(const std::optional<SceneRun>& run);
// The answer of `scene`: one line of JSON.
std::string SceneJson(const std::optional<decima::GameStates>& states, const std::optional<decima::TopCamera>& camera, const std::optional<SceneRun>& run);

// `scene`, `scene pair MS`, `scene pair MS around` and `scene pair off`. False for any other request. It may take half a second, and holds nothing meanwhile.
bool SceneCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
