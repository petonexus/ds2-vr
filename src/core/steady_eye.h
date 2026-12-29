// The height of the eyes over a body that walks. The game moves its camera with the head of the animation, which bobs with
// every step, and lifts the body over steps in a single frame. Neither belongs in a headset.
#pragma once

#include <optional>

namespace core {

class SteadyEye {
public:
    static constexpr double kStanding = 1.72;  // of this one player, between two breaths

    // Once per frame. Heights in the world and in metres: the ground under the body, and the eyes of the animation. Gives
    // the height the view should have. A slope is followed without delay, and a step within a few frames.
    // `head_down` says that the player's own head is down in the room (core::HeadDown). That head lowers the view itself,
    // so the view stays at standing height and the game's crouch does not lower it a second time. It stays there after the
    // head comes up, until the animation stands again or three seconds pass. A crouch of the stick alone lowers the view.
    // A quiet on-foot view can measure the standing reference once, independently of fit and head recentering.
    // `stays_low` says that the game keeps him crouched, whatever the height of the animation. With the breath held he creeps with its
    // head less than 25 cm under standing, so it passed for standing, and the view went up over bent legs at each of his five walks of
    // 26 December 2026 (S010, 24:57 to 26:27). So the view keeps the lowest place that it has come to since.
    // A jump follows the root through the landing. A seat has its own level independent of standing. A saddle rests as a walker
    // does, and keeps as near to the ride under it as a seat.
    enum class Motion { Ordinary, Jump, Seat, Saddle };
    double Follow(double ground, double eyes, double seconds, bool head_down = false, bool quiet = false,
                  Motion motion = Motion::Ordinary, bool stays_low = false);
    void Reset() { state_.reset(); }
    // An interruption of the same walk keeps the blend. Changing seats ends
    // the walk but preserves its measured standing height for dismount.
    void ChangeMount() {
        Reset();
        settling_.reset();
    }
    // Whether the animation has the player crouched, filtered like the rest. Empty until there is a body to measure.
    std::optional<bool> crouched() const;
    std::optional<double> height_above_ground() const;
    // Signed distance below standing, independent of the moving ground. Negative during a rebound above standing.
    double below_standing() const;
    std::optional<double> standing() const { return standing_; }  // empty until a quiet on-foot measurement

private:
    struct State {
        double first, second;  // the ground through one and through two filters in a row
        double slow;           // the eyes over the ground, without the steps
        double level;          // the same, as the view has it
        std::optional<double> held;  // where it rests. Empty while the player crouches or gets up
        std::optional<double> lowest;  // of `slow`, since the game keeps him low
        double settled = 0;    // seconds since it last moved
        double lift = 0;       // what keeps the view up while the head is down: standing over the level, and then fading out
        double hold = 0;       // seconds that it is still kept up after the head comes up
        double quiet = 0;
        Motion motion = Motion::Ordinary;
    };
    std::optional<State> state_;
    std::optional<double> standing_;
    std::optional<double> settling_;  // displayed height while the first quiet reference is blending in
};

}  // namespace core
