#include "decima/scene_camera.h"

#include <cmath>
#include <cstdint>

#include "decima/memory.h"
#include "decima/present_gate.h"

namespace decima {
namespace {

constexpr std::size_t kField = 0x3D4, kNearSharp = 0x3FC, kFarSharp = 0x404, kOfScene = 0x501;  // of CameraEntity

}  // namespace

std::optional<TopCamera> ReadTopCamera(const void* cut_every_view) noexcept {
    const auto view = ReadCutView(cut_every_view);
    float field = 0, near_sharp = 0, far_sharp = 0;
    std::uint8_t of_scene = 0;
    if (!view || !view->last || !ReadMemory(view->last + kField, field) || !(field > 0 && field < 180) ||
        !ReadMemory(view->last + kOfScene, of_scene) || of_scene > 1) return {};
    TopCamera camera{of_scene == 1, {}};
    if (ReadMemory(view->last + kNearSharp, near_sharp) && ReadMemory(view->last + kFarSharp, far_sharp) &&
        std::isfinite(near_sharp) && std::isfinite(far_sharp) && near_sharp > 0 && far_sharp >= near_sharp)
        camera.focus = {near_sharp, far_sharp};
    return camera;
}

}  // namespace decima
