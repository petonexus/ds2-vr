// Where the arms hang and where the gloves were put, pose by pose, with the pair and its kind: for the log of a headset session. On 25 December
// 2026 a glove of his went 2 cm aside for 70 ms while the hand was still, soon after a late pair, and nothing in the log could tell why.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "core/pose.h"

namespace ds2 {

class ArmsLog {
public:
    struct Pose {
        std::uint64_t tick = 0;   // GetTickCount64
        std::uint64_t pair = 0;   // the last one shown before it, numbered as `pair_load.last_pair`
        bool single = false;      // the last one was drawn with one eye
        core::Vec3 base{};        // a point before the eyes that the arms were given, in the model: it rests while the player stands
        std::array<std::optional<core::Vec3>, 2> gloves{};  // the middle knuckles, left and right, in the model
    };
    void Note(const Pose& pose);
    // {"last": tick, "pair": number, "poses": [[ms before the last, pairs before the last, single, [x, y, z] of the base, left, right], ...]},
    // millimetres. Read by tools/arms_log.py.
    std::string Json() const;

private:
    static constexpr std::size_t kPoses = 96;  // three seconds, as PairLoad: the log asks more often
    mutable std::mutex lock_;
    std::array<Pose, kPoses> last_{};
    std::uint64_t count_ = 0;
};

ArmsLog& GameArmsLog();

}  // namespace ds2
