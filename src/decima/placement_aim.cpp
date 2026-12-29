#include "decima/placement_aim.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

bool Rotation(const BodyFrame& frame) noexcept {
    const auto unit = [](core::Vec3 v) { return std::abs(core::Length(v) - 1) < .002f; };
    return unit(frame.right) && unit(frame.forward) && unit(frame.up) &&
           core::Length(core::Cross(frame.right, frame.forward) - frame.up) < .004f;
}

}  // namespace

std::optional<BodyFrame> PlacementHand(const BodyFrame& neutral, const core::Pose& aim) noexcept {
    const auto through = [&](core::Vec3 v) { return neutral.right * v.x + neutral.up * v.y - neutral.forward * v.z; };
    const auto offset = through(aim.position);
    BodyFrame hand{neutral.position, through(core::Rotate(aim.orientation, {1, 0, 0})),
                   through(core::Rotate(aim.orientation, {0, 0, -1})),
                   through(core::Rotate(aim.orientation, {0, 1, 0}))};
    hand.position[0] += offset.x;
    hand.position[1] += offset.y;
    hand.position[2] += offset.z;
    if (!Rotation(hand) || !std::ranges::all_of(hand.position, [](double v) { return std::isfinite(v); })) return {};
    return hand;
}

std::uintptr_t ImaginaryMeshOwner(const void* component) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(component);
    std::uintptr_t preview = 0;
    return at && ReadMemory(at + 0x48, preview) ? preview : 0;
}

bool IsFieldRopeMesh(const void* component, std::uintptr_t selector) noexcept {
    constexpr std::uintptr_t kSelector = 0xA1DED00, kFieldRopeMesh = 0x3291D18;
    std::uintptr_t table = 0;
    return component && selector > kSelector && ReadMemory(reinterpret_cast<std::uintptr_t>(component), table) &&
           table == selector - kSelector + kFieldRopeMesh;
}

bool IsPlacementRequest(const void* request, std::uintptr_t preview) noexcept {
    constexpr std::size_t kOwner = 0xA0, kTransform = 8;
    const auto at = reinterpret_cast<std::uintptr_t>(request);
    std::uintptr_t owner = 0;
    return at && preview && ReadMemory(at + kOwner, owner) && owner == preview && ReadWorldFrame(at + kTransform);
}

bool RedirectPlacementTransform(void* transform, const BodyFrame& hand) noexcept {
    if (!transform || !ReadWorldFrame(reinterpret_cast<std::uintptr_t>(transform)) || !Rotation(hand) ||
        !std::ranges::all_of(hand.position, [](double v) { return std::isfinite(v); })) return false;
    const std::array axes{hand.right, hand.forward, hand.up};
    static_assert(sizeof axes == 9 * sizeof(float));
    std::memcpy(transform, hand.position.data(), sizeof hand.position);
    std::memcpy(static_cast<std::byte*>(transform) + sizeof hand.position, axes.data(), sizeof axes);
    return true;
}

bool RedirectPlacement(void* request, std::uintptr_t preview, const BodyFrame& hand) noexcept {
    return IsPlacementRequest(request, preview) && RedirectPlacementTransform(static_cast<std::byte*>(request) + 8, hand);
}

}  // namespace decima
