// The game sits the figure down by itself, with a camera of its own, when nothing was pressed for a while. It cannot see that
// a player who only stands there is there, so a worn and tracked headset says so for as long as it goes on.
#pragma once

#include <cstdint>

namespace xr { struct StereoFrame; }

namespace ds2 {

// The last head seen on the walking player. It speaks for that player alone, and only while it is fresh.
struct RestHeadSeen {
    static constexpr std::uint64_t kFreshMs = 125;
    const void* player = nullptr;
    std::uint64_t at = 0;

    bool Speaks(const void* walking, std::uint64_t now) const {
        return player && player == walking && now >= at && now - at <= kFreshMs;
    }
};

class RestHead {
public:
    // Each frame of the headset. `worn`: the session has the focus, the head is tracked and both eyes show free movement.
    void Observe(bool worn, const xr::StereoFrame& frame);

    // Whether this frame has a head of its own. A frame that repeats the last one's says nothing new.
    bool Fresh(bool worn, std::uint64_t serial) {
        const bool fresh = worn && serial > serial_;
        serial_ = worn ? serial : 0;
        return fresh;
    }

private:
    std::uint64_t serial_ = 0;
};

}  // namespace ds2
