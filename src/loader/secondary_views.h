// The host prepares secondary views for a known build. Written only at static attach.
#pragma once

#include <atomic>

namespace ds2vr {
inline constinit bool secondary_views_prepared = false;
inline constinit bool native_graphics_requested = false;
inline constinit bool advanced_graphics_requested = false;
struct GraphicsTrial {
    std::atomic<unsigned> loads{}, applied{}, suppressed{};
};
inline constinit GraphicsTrial graphics_trial;
}  // namespace ds2vr
