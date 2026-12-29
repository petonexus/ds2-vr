// Which head of the player each picture was drawn with. The thread that builds the camera of a frame says which head it
// took, once a frame and in order. The thread that presents asks, once a picture. A picture may be presented before or
// after the camera of the next frame is built, and a frame may never be presented: each picture takes the frame built
// before it whose age is the usual one, and forgets those before it.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>

#include "core/pose.h"

namespace core {

// Why a picture needs an estimated head. A nonzero serial still has to be found in this headset session.
enum class HeadMiss { NoCamera, Expired, NoSerial, Stale, NotFound, Count };

struct PictureHead {
    std::uint64_t serial;
    HeadMiss miss;
    constexpr PictureHead(std::uint64_t value = 0, HeadMiss why = HeadMiss::NoSerial)
        : serial(value), miss(value ? HeadMiss::NotFound : why) {}
    struct BoardView {
        std::uint64_t exit = 0;
        Vec3 forward, up;
        std::array<double, 3> position{};
        bool stereo = false;
    } board;
    std::uint64_t draw_id = 0, pose_lease = 0;  // association to Present is estimated
    std::uint64_t lens = 0;  // with one eye at a time the head whose field drew it: its own, or an earlier one when it names none
    // A new tracking session can issue the same serial. A serial alone cannot identify a pose.
    bool Names(std::uint64_t sent_serial, std::uint64_t sent_lease) const {
        return serial && serial == sent_serial && pose_lease && pose_lease == sent_lease;
    }
    std::int64_t draw_qpc = 0;
    float light = 1;  // from 0 to 1: a scene seen all around goes dark for a moment where it jumps
};

class FrameHeads {
public:
    explicit FrameHeads(std::int64_t per_second) : per_second_(per_second) {}

    // `head` names the head the frame's camera took, 0 for none. `at` is when, on the clock of `per_second`.
    void Drew(PictureHead head, std::int64_t at);
    // The head of the frame presented at `at`, or 0 when no frame fits.
    std::uint64_t Shown(std::int64_t at) { return Match(at).serial; }
    PictureHead Match(std::int64_t at);

private:
    struct Frame {
        PictureHead head;
        std::int64_t at;
    };
    static constexpr std::size_t kFrames = 32, kAges = 15;

    const std::int64_t per_second_;
    std::mutex lock_;
    std::array<Frame, kFrames> frames_{};
    std::size_t first_ = 0, count_ = 0;
    std::array<std::int64_t, kAges> ages_{};  // recent camera-to-present delays
    std::size_t next_age_ = 0, age_count_ = 0;
};

}  // namespace core
