// Which step of the headset's frame loop took the longest: where the loop stood when the headset got nothing new.
// One thread uses it. Times are ticks of any steady clock.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

namespace core {

enum class FrameStep : std::uint8_t { Between, WaitFrame, BeginFrame, AcquireImage, WaitImage, LocateViews, Draw, ReleaseImage, EndFrame, Count };

inline const char* FrameStepName(FrameStep step) {
    constexpr const char* names[]{"between frames", "wait for the frame", "begin the frame", "acquire the image", "wait for the image",
                                  "locate the eyes", "draw", "release the image", "end the frame"};
    const auto at = static_cast<std::size_t>(step);
    return at < static_cast<std::size_t>(FrameStep::Count) ? names[at] : "unknown";
}

struct LongestStep {
    FrameStep step = FrameStep::Between;
    std::int64_t ticks = 0;

    void Merge(LongestStep other) {
        if (other.ticks > ticks) *this = other;
    }
};

class FrameSteps {
public:
    // The step before this one ends here.
    void Enter(FrameStep step, std::int64_t now) {
        if (since_) running_.Merge({step_, now - since_});
        if (step_ == FrameStep::EndFrame) end_ = now - since_;
        // The runtime names the display time when the wait ends. What comes later delays the next frame, not this one.
        if (step_ == FrameStep::WaitFrame) due_.Merge(std::exchange(running_, {}));
        step_ = step;
        since_ = now;
    }
    // The longest one until the end of the last wait, since the last call.
    LongestStep Take() { return std::exchange(due_, {}); }
    // How long the last frame was in the runtime's hands at its end.
    std::int64_t last_end() const { return end_; }

private:
    FrameStep step_ = FrameStep::Between;
    std::int64_t since_ = 0, end_ = 0;
    LongestStep running_, due_;
};

}  // namespace core
