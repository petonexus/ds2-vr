#pragma once

#include "xr/session.h"

namespace xr {

class GapHead {
public:
    void Arm(std::uint64_t tick) {
        next_ = tick + kInterval;
        until_ = tick + 1000;
    }
    bool Due(std::uint64_t now) {
        if (now < next_ || now >= until_) return false;
        next_ = now + kInterval;
        return true;
    }

private:
    static constexpr std::uint64_t kInterval = 65;  // substantially below the 150 ms pose age limit
    std::uint64_t next_ = 0, until_ = 0;
};

struct HeadQuery {
    PFN_xrConvertWin32PerformanceCounterToTimeKHR convert;
    PFN_xrLocateViews locate;
    XrInstance instance;
    XrSession session;
    XrSpace space;
    std::optional<StereoFrame> Read(XrTime last, std::uint64_t epoch, std::uint64_t& serial) const;
};

}  // namespace xr
