// Measures how the view moves by itself: the game's own camera, the player's body and the view we make of them, by frame.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decima/arm_pose.h"
#include "decima/view_source.h"

namespace ds2 {

// Keep the clocks and root from the builder call. The producer later confirms the actual tracked eye.
struct PathCapture {
    std::uint64_t run, tick;
    std::int64_t qpc;
    std::optional<decima::BodyFrame> body;
};
namespace views { struct Construction; }
std::optional<PathCapture> BeginPathFrame();
void RecordPath(const PathCapture& when, const views::Construction& frame, bool tracked);
// path start|stop, path AFTER, or path marks AFTER for the same rows plus their tracked eyes.
bool PathCommand(std::string_view request, char* answer, std::size_t size);
void StopPath();

}  // namespace ds2
