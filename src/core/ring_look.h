// The words for the ring terminal in the player's room, beside the ring, while he looks at his left wrist. A finger on that wrist opens
// it, as it opens the game's menu everywhere else (core::WristTouch).
//
// The room's own prompt stood before the eyes for as long as he was there, and named a button that he did not find (headset session
// of 2026-12-25, 22:44 and 22:53). The first words here asked for a hand that points at the ring and holds its Grip. In the session of
// 2026-12-26 (18:07 to 18:43) he closed it thirteen times and nothing opened: at ten of them his finger lay on the wrist, within 5 cm
// of the watch, and a hand so near has the ring beside or behind it. core::WristTouch finds five touches in that half minute.
#pragma once

#include <optional>

#include "core/panel_place.h"
#include "core/pose.h"
#include "core/wrist.h"

namespace core {

class RingLook {
public:
    static constexpr float kAway = 45;  // degrees from the middle of the view to the ring: he looks elsewhere

    // Once per frame of the headset. `offered`: the game would open the terminal now. `ring`: the back of the left wrist (WristPanel).
    // Only while he looks: a wrist that lies in the lap with its back to the eyes would keep a glance alone.
    bool Follow(bool offered, const std::optional<Pose>& head, const std::optional<Pose>& ring) {
        const bool looks = offered && head && ring && LookingAtWrist(*head, ring->position, looks_ ? kAway : WristGlance::kTake);
        return looks_ = looks ? glance_.Follow(*head, *ring) : glance_.Drop();
    }

private:
    WristGlance glance_;
    bool looks_ = false;
};

// Where its words stand: over the ring as the viewer sees it, clear of the ring itself, and facing the eyes. As wide as a hand.
// Nothing for a ring at the eyes, or straight over or under them along the head's own up.
inline std::optional<PanelPlane> CardOverRing(const Pose& head, Vec3 ring, float aspect) {
    constexpr float kOver = .08f, kWidth = .17f;
    const auto up = Rotate(head.orientation, {0, 1, 0});
    const auto position = ring + up * kOver, back = head.position - position;
    const float away = Length(back);
    if (!(away >= .10f) || !(aspect > 0)) return {};
    const auto z = back * (1 / away), side = Cross(up, z);
    const float level = Length(side);
    if (!(level >= .05f)) return {};
    const auto x = side * (1 / level);
    return PanelPlane{{FromAxes(x, Cross(z, x), z), position}, kWidth, kWidth / aspect};
}

}  // namespace core
