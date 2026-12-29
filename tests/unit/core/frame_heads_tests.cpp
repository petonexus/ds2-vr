// Which head each picture was drawn with, from frames and presents in the orders a game can give them, in milliseconds.
#include "core/frame_heads.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

constexpr std::int64_t kFrame = 28;  // milliseconds between two frames, at 36 pairs a second

// Frames 1 to 20, the camera of each built every 28 ms and its picture presented `lag` ms later; `skipped` is never
// presented. True when every present named its own frame.
bool EachOwn(std::int64_t lag, std::initializer_list<std::uint64_t> skipped = {}, std::int64_t jitter = 0) {
    core::FrameHeads heads(1000);
    bool all = true;
    std::int64_t presented = 0;
    for (std::uint64_t frame = 1; frame <= 21; ++frame) {
        const std::int64_t built = static_cast<std::int64_t>(frame) * kFrame;
        // Presents fall due in order; each one before this camera is presented first.
        for (std::uint64_t due = presented + 1; due < frame; ++due) {
            const std::int64_t at = static_cast<std::int64_t>(due) * kFrame + lag + (due % 2 ? jitter : -jitter);
            if (at >= built) break;
            presented = static_cast<std::int64_t>(due);
            bool skip = false;
            for (const auto gone : skipped) skip = skip || gone == due;
            if (!skip) all = all && heads.Shown(at) == due;
        }
        heads.Drew(frame, built);
    }
    return all;
}

void Orders() {
    Check(EachOwn(11), "each picture presented 11 ms after its camera names its own head");
    Check(EachOwn(11, {}, 4), "and so when that time wavers by 4 ms either way");
    Check(EachOwn(36), "a render thread a frame ahead: the next camera is built before the picture is presented");
    Check(EachOwn(11, {5}), "a frame that is never presented does not shift the heads of those after it");
    Check(EachOwn(36, {5, 9}), "nor with the render thread a frame ahead");
}

void Nothing() {
    core::FrameHeads heads(1000);
    Check(heads.Shown(100) == 0, "a picture with no frame before it has no head");
    heads.Drew(7, 100);
    Check(heads.Shown(90) == 0, "a frame built after the picture is not its frame");
    Check(heads.Shown(400) == 0, "a frame older than a quarter of a second is forgotten");
    heads.Drew(0, 500);
    Check(heads.Shown(511) == 0, "a frame drawn without the player's head names none");
}

void Misses() {
    using core::HeadMiss;
    core::FrameHeads frames(1000);
    frames.Drew(7, 100);
    Check(frames.Match(91).miss == HeadMiss::NoCamera && frames.Match(350).serial == 7, "a future camera is retained until due");
    frames.Drew(2, 400);
    Check(frames.Match(651).miss == HeadMiss::Expired, "a camera over 250 ms old is reported as expired");
    frames.Drew(0, 690);
    Check(frames.Match(701).miss == HeadMiss::NoSerial, "a camera without tracking supplied no serial");
    frames.Drew({0, HeadMiss::Stale}, 702);
    Check(frames.Match(715).miss == HeadMiss::Stale, "a faded sample has its own reason");
    core::FrameHeads full(1000);
    for (unsigned i = 1; i <= 72; ++i) full.Drew(i, i);
    Check(full.Shown(73) == 41, "only the 32 latest unclaimed cameras survive wraparound");
    for (unsigned i = 42; i <= 72; ++i) {
        if (full.Shown(32 + i) != i) return Check(false, "order survives wraparound");
    }
    Check(full.Match(106).miss == HeadMiss::NoCamera, "every retained camera was consumed once");
}

}  // namespace

int main() {
    Orders();
    Nothing();
    Misses();
    std::printf(g_failures ? "frame heads: %d checks failed\n" : "frame heads: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
