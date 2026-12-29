#pragma once

#include <atomic>

#include "decima/render_stereo.h"

namespace decima::detail {

struct RendererSites {
    const void* const* renderer;
    const void* const* modes;
    const std::uint32_t* count;
    const void* vtable;
    const void* destructor;
    bool (*dlss)() noexcept = nullptr;  // whether a pair that starts now goes through DLSS
};

// Internal synchronous callback state. The entry point checks the native call site before entering it.
class StereoRenderer {
public:
    explicit StereoRenderer(RendererSites sites);
    bool Frame(const void* renderer, bool request, std::uint64_t now, std::uint64_t thread, float scale);
    bool Busy() const noexcept;
    bool NeedsFrame() const noexcept;
    RenderLeaseState Restoration() const noexcept;

private:
    struct Identity {
        const void* renderer;
        const void* modes;
        const void* resources;
        const void* context;
        bool operator==(const Identity&) const = default;
    };

    static std::optional<RenderSettingsSnapshot> Read(void* self) noexcept;
    static RenderExchange Exchange(void* self, const RenderSettingsSnapshot& expected, RenderSetting field,
                                  const RenderSettings& replacement) noexcept;
    std::optional<Identity> Identify(const void* renderer) const noexcept;
    bool SameTarget() noexcept;
    void Publish();

    const RendererSites sites_;
    RenderSettingsLease lease_;
    std::mutex frame_;
    std::atomic<std::uint64_t> owner_ = 0;
    std::atomic<bool> request_seen_ = false, target_invalidated_ = false;
    std::atomic<RenderLeaseState> status_ = RenderLeaseState::Idle;
    std::optional<Identity> identity_;
    std::uint64_t lifetime_ = 0, last_ = 0;
};

}  // namespace decima::detail
