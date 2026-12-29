// Keeps the Odradek at the player's left shoulder. In first person the game hangs it from its camera, which the mod turns with
// the head, so it would stay in the middle of the view wherever the player looks.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "core/live.h"
#include "decima/odradek_arm.h"
#include "ds2/eyes.h"

namespace ds2 {

struct HandsNow;

// Whose view the game's camera is: not the player's own, or his first person on foot (a ladder too) or on a ride.
enum class SensorView : std::uint8_t { Other, OnFoot, Riding };

// Whether the headset shows the world from the player's own eyes, for a caller on another thread than the camera's.
class OwnEyes {
public:
    // A long frame, or a pair that is late, is not the end of it. Another camera or a flat picture is, at once.
    static constexpr std::uint64_t kLastsMs = DrawnEyes::kGoneMs;

    void Note(SensorView view, Drawn drawn, std::uint64_t now) {
        seen_ = view == SensorView::Other || drawn == Drawn::Flat ? 0 : now << 2 | static_cast<std::uint64_t>(view);
    }
    SensorView Seen(std::uint64_t now) const {
        const auto seen = seen_.load(), at = seen >> 2;
        return seen && (now <= at || now - at <= kLastsMs) ? static_cast<SensorView>(seen & 3) : SensorView::Other;
    }

private:
    std::atomic<std::uint64_t> seen_ = 0;  // the tick above, the view in the two bits below
};

void StartShoulderSensor(const live::Host& host, const decima::OdradekArmType& type = decima::GameOdradekArm());
void StopShoulderSensor();
// After each update of the player's camera.
void NoteSensorView(SensorView view, const void* player, std::uint64_t now);
// Out of sight until that tick, with the whole arm: only his hands are drawn, and the game hides the arm with the body alone.
void HideShoulderSensor(std::uint64_t until);
// After each update in which the mod posed the player's model: which way it drew the trunk.
void FeelShoulderSensor(std::uint64_t now, const HandsNow& hands);
// `odradek`: where the arm and its sensor are, seen from the player's body. False for any other request.
bool OdradekCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
