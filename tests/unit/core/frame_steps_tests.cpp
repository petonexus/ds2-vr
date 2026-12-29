// The step that held the headset's frame loop, and the frame that it delayed.
#include "core/frame_steps.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using core::FrameStep;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::printf("FAIL: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    core::FrameSteps steps;
    std::int64_t now = 1000;
    const auto spend = [&](FrameStep step, std::int64_t ticks) {
        steps.Enter(step, now);
        now += ticks;
    };
    const auto frame = [&](std::int64_t wait, std::int64_t draw, std::int64_t end) {
        spend(FrameStep::WaitFrame, wait);
        spend(FrameStep::Draw, draw);
        spend(FrameStep::EndFrame, end);
        spend(FrameStep::Between, 1);
    };
    Check(!steps.Take().ticks, "nothing yet");
    frame(8, 2, 1);
    auto took = steps.Take();
    Check(took.step == FrameStep::WaitFrame && took.ticks == 8, "an ordinary frame waits most");

    frame(8, 2, 700);
    took = steps.Take();
    Check(took.step == FrameStep::WaitFrame && took.ticks == 8, "a late end does not delay the frame that it ends");
    frame(8, 2, 1);
    took = steps.Take();
    Check(took.step == FrameStep::EndFrame && took.ticks == 700, "but the one after it");
    frame(8, 2, 1);
    Check(steps.Take().ticks == 8, "and is told once");

    frame(500, 2, 1);
    took = steps.Take();
    Check(took.step == FrameStep::WaitFrame && took.ticks == 500, "a late wait delays its own frame");

    // Three frames to a pair: nobody asks until the next pair is shown.
    frame(8, 300, 1);
    frame(8, 2, 1);
    frame(8, 2, 1);
    took = steps.Take();
    Check(took.step == FrameStep::Draw && took.ticks == 300, "the longest of several frames is kept");
    frame(8, 2, 60);
    Check(steps.last_end() == 60, "how long the runtime kept the last frame is known at once");
    frame(9, 2, 1);
    Check(steps.last_end() == 1, "and is the last frame's alone");
    Check(std::string(core::FrameStepName(took.step)) == "draw" && std::string(core::FrameStepName(FrameStep::EndFrame)) == "end the frame" &&
              std::string(core::FrameStepName(FrameStep::Count)) == "unknown", "each has its own name");
}
