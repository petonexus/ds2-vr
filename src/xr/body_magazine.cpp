#include "xr/body_feed.h"

namespace xr {

// The spare waits at the left hip until a hand takes it, and an ejected one falls beside it. It depends on the gun alone, so
// neither a left hand out of sight nor a burst nor a sample that the game answers as stale makes it blink.
void BodyFeed::ShowSpare(const StereoFrame& frame, const ControllerFrame& controllers, std::uint64_t located, bool possible) {
    if (!possible || !hand_fed_ || drum_) {
        dropped_.reset();
        return;
    }
    if (dropped_) spare_ = dropped_->Sample(located, long_fed_, Ahead(Hand::Left, controllers.pose.left.grip.pose), Ahead(Hand::Right, controllers.pose.right.grip.pose));
    const auto& look = frame.views[0].pose.orientation;
    const auto& l = frame.views[0].pose.position;
    const auto& r = frame.views[1].pose.position;
    const auto hip = hips_.Magazine({{look.x, look.y, look.z, look.w}, {(l.x + r.x) / 2, (l.y + r.y) / 2, (l.z + r.z) / 2}}, located);
    // Taken, it is in the hand, even while the cameras do not see that hand.
    if (reload_.Carrying(located)) spare_.fresh.reset();
    else spare_.fresh = hip;
    spare_.pickup = 1;
    spare_.long_gun = long_fed_;
}

}  // namespace xr
