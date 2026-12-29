#pragma once

#include <cstdint>

namespace xr {

// QPC brackets of the actual runtime calls, populated only for an armed trace.
struct FrameObservation {
    std::int64_t wait_in = 0, wait_out = 0, end_in = 0, end_out = 0;
    std::int32_t wait_result = 0, begin_result = 0, end_result = 0;
    bool late_selection = false;
};

}  // namespace xr
