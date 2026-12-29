// The frames that the game draws and keeps off the screen, while the mod holds first person.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "core/live.h"

namespace decima { struct EyeRecords; }

namespace ds2 {

// A cut hides one or two frames, and a change of camera a few in a row. A view that goes on asking hides them all: the headset
// kept one picture for 8, 14 and 4 s while the game drew 54 frames a second (run S050). Past the length of a cut,
// the frames are shown.
class HiddenRun {
public:
    static constexpr std::uint32_t kCut = 8;

    // Once a frame. `held`: the mod holds the camera's head or draws a pair. True when a frame that would be hidden is to be shown.
    bool Show(bool hidden, bool held) noexcept {
        length_ = hidden && held ? length_ + 1 : 0;
        return length_ > kCut;
    }
    std::uint32_t length() const noexcept { return length_; }

private:
    std::uint32_t length_ = 0;
};

// Both on the render thread, around the consumer of the views. Before: `pair` is the pair about to be drawn, or null. After: the
// renderer that took the views.
void BeforeViews(const void* source, decima::EyeRecords* pair, bool held);
void AfterViews(void* renderer);

void StartHiddenFrames(const live::Host& host);
void StopHiddenFrames();
std::string HiddenFramesReport();

}  // namespace ds2
