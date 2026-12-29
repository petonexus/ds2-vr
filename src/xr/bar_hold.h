// The hands on the motorcycle's handlebar, each for itself. The gloves keep their place on the bar, which the game turns, and
// the controllers behind them go on moving: both together steer as a real bar does, by the turn of the line between them, and one
// alone by its way to the side, as on the truck's lever.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/body_request.h"
#include "core/grip_sample.h"
#include "core/lever_state.h"
#include "core/pad_lease.h"
#include "xr/touch_input.h"

namespace xr {

class BarHold {
public:
    struct Sample {
        const core::GripSample& hands;  // where the gloves are, in the frame of `bar`
        const std::array<std::optional<core::Pose>, 2>& physical;  // the same controllers before any turn by stick
        std::optional<core::Pose> head;  // beside `physical`
        const ControllerFrame& frame;
        std::optional<core::BarPlaces> bar;
        bool duplicate = false;  // the game took an earlier sample of this tick
        bool takes = false;      // a hold may start. One that exists goes on without it
    };
    void Drive(core::PadSample& pad, const Sample& now);
    // No handlebar in this sample. A hold only outlives a short gap.
    void Miss(std::uint64_t now);
    void LetGo(const char* why);
    bool Holding(std::size_t side) const { return hands_[side].held; }
    bool Any() const { return hands_[0].held || hands_[1].held; }
    bool Both() const { return hands_[0].held && hands_[1].held; }
    core::BarState state() const;
    // Says to the mod which hands of this sample are on the bar. The mod draws them there, in the frame that draws the bar. A hand
    // that the cameras lose stays on it for as long as the hold outlives the loss.
    void Draw(core::GripSample& hands, const ControllerFrame& frame);
    bool TakeClick(std::size_t side) { return std::exchange(hands_[side].click, false); }
    // Whether the second hand came to the bar since the last time this was asked.
    bool TakeBoth() { return std::exchange(both_, false); }

private:
    struct Grip {
        bool held = false, open = false, click = false;
        std::uint64_t at = 0, seen = 0, closed = 0;  // the last sample, the last one with a pose, and an unanswered close
        std::optional<std::uint64_t> full;           // since when the game has something else in this hand
        std::optional<core::Pose> drawn;             // the controller when it was last seen
        core::HandCurl curl{};
    };
    void Release(Grip& hand, const char* why);
    void Follow(std::size_t side, std::uint64_t time, const Sample& now);
    bool Aim(std::uint64_t time, float passed, const Sample& now);
    void Steer(core::PadSample& pad, const Sample& now);

    std::array<Grip, 2> hands_{};
    bool both_ = false;
    unsigned steers_ = 0;    // the hands that turn the bar, the left one in bit 0
    float straight_ = 0;     // where they go straight on: the turn of the line between two, the place to the side of one
    float aim_ = 0;          // how far they turn it, from -1 to 1
    float aside_ = 0;        // where a single hand is to the side, without its tremble
    float steering_ = 0;     // what the bike's stick got last
    bool thumb_ = false;     // the left stick has the steering
    bool catching_ = false;  // the steering is on its way back to the hands
    std::uint64_t steered_ = 0, seen_ = 0;
    const char* let_go_ = "none";
};

}  // namespace xr
