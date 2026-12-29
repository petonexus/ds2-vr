// A look at what the game draws at a reduced size, to tell whether the coarse hologram is drawn as technique 29 ("extra
// forward"), which has a target of its own that is smaller than the picture: the items of each technique in each view, frame by
// frame, and the size of that target. It only records.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/live.h"
#include "decima/forward_extra.h"

namespace ds2 {

// What the draw was given in the frames since the probe was started. The game draws once for each view that has items, so a
// frame is one or two calls; a view with no items is not there.
class ExtraForwardLog {
public:
    static constexpr std::size_t kFrames = 8;  // the oldest frame is given up first
    static constexpr std::size_t kViews = 4;   // of one frame; one more starts the next frame

    void Clear();
    // One call of the draw, with the game's frame number if it could be read. It belongs to the frame before it when that has the
    // same number and a lower view; otherwise it starts a frame.
    void Note(std::optional<std::uint32_t> frame, const decima::ExtraForwardDraw& draw);
    // `armed` and the frame the game is in now, then the frames seen (`frames`), the calls, the frames with an item of
    // technique 29 (`with_extra`) and the last frames, oldest first: one line of JSON.
    std::string Json(bool armed, std::optional<std::uint32_t> now) const;

private:
    struct Frame {
        std::optional<std::uint32_t> number;
        std::array<decima::ExtraForwardDraw, kViews> views;
        std::size_t count = 0;
        bool extra = false;  // it has an item of technique 29
    };
    mutable std::mutex lock_;
    std::uint64_t calls_ = 0, frames_ = 0, with_extra_ = 0;
    std::vector<Frame> recent_;
};

// Hooks the draw, if this build has it. It records from the mod's start, so `tech29` answers at once.
void StartExtraForwardProbe(const live::Host& host);
void StopExtraForwardProbe();
// `tech29` answers what was seen since the start or since `tech29 start`, which begins from nothing; `tech29 stop` stops recording
// and keeps it. One line of JSON. False for any other request.
bool ExtraForwardCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
