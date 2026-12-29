// The arc and the ring of a grenade launcher. The game draws them towards the point that the camera looks at, while the grenade
// of a gun in the tracked hand leaves along the barrel. Inside the game's own preview the launch gets the barrel's direction
// too, so the ring lies where the grenade lands. Nothing of the game is written.
#pragma once

#include <cstdint>
#include <optional>

#include "core/live.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartLaunchPreview(const live::Host& host);
void StopLaunchPreview();

// Around one native preview, on its own thread, with the gun that the tracked hand holds. For any other gun it does nothing.
class LaunchPreview {
public:
    LaunchPreview(const void* reticle, const std::optional<decima::Gun>& held);
    ~LaunchPreview();
    LaunchPreview(const LaunchPreview&) = delete;
    LaunchPreview& operator=(const LaunchPreview&) = delete;
};

// After the game has resolved a launcher's barrel. The preview asks for it just before each launch it works out.
void NoteLauncherBarrel(const void* behaviour, const void* transform);

struct LaunchPreviews {
    std::uint64_t count = 0;  // launches worked out along the barrel
    float turned = 0;         // degrees between the last one and the way the camera would have sent it
};
LaunchPreviews BarrelPreviews();

}  // namespace ds2
