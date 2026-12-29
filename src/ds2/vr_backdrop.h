// The soft continuation of the eyes' picture, where it stands and when it is drawn again.
#pragma once

#include <d3d12.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "core/eyes.h"
#include "render/backdrop.h"
#include "render/gpu_work.h"
#include "xr/convert.h"
#include "xr/session.h"

namespace ds2 {

class VrBackdrop {
public:
    // "set backdrop.test 1" on the development host paints it magenta. What a headset shows beside a fast turn is then either
    // this layer or nothing.
    static inline const std::atomic<double>* test = nullptr;
    static constexpr float kAway = 20;  // metres: the eyes see it as far as the horizon, within a fifth of a degree

    // A headset without it still shows the world, with black past the picture.
    void Open(ID3D12Device* device, std::int64_t format, render::GpuWork& gpu, std::function<void()> shown) {
        std::string ignored;
        picture_ = render::Backdrop::Create(device, static_cast<DXGI_FORMAT>(format), ignored);
        gpu_ = &gpu;
        layer_.width = layer_.height = render::Backdrop::kSize;
        layer_.keep = true;
        layer_.can_draw = [this] { return gpu_->overlay_available(); };
        layer_.shown = std::move(shown);
    }

    // Behind the picture as it is submitted, turn correction and all: past its edge the same directions go on.
    static xr::QuadPlane Behind(const xr::DrawnEyes& drawn) {
        auto eyes = *drawn.poses;
        for (std::size_t i = 0; drawn.projection_turn && i < eyes.size(); ++i) eyes[i].orientation = (*drawn.projection_turn)[i];
        const auto head = core::HeadFromEyes({xr::ToCore(eyes[0]), xr::ToCore(eyes[1])});
        const auto at = head.position + core::Rotate(head.orientation, {0, 0, -kAway});
        const auto& q = head.orientation;
        return {{{q.x, q.y, q.z, q.w}, {at.x, at.y, at.z}}, 2 * kAway * render::Backdrop::kReachX, 2 * kAway * render::Backdrop::kReachY};
    }

    // For the frame being drawn. `source` is the picture that the eyes show, `id` names it and `drawn` says how it was drawn.
    void Follow(xr::DrawnEyes& drawn, const render::SbsSource* source, std::uint64_t id, float light) {
        drawn.under = nullptr;
        if (!picture_ || !source || !drawn.poses || !(light > 0)) return;
        layer_.plane = Behind(drawn);
        layer_.pixels = {id, {}, light};
        layer_.draw = [this, source, light, fov = drawn.fov](ID3D12Resource* image) {
            std::string ignored;
            bool recorded = false;
            return gpu_->TryOverlay([&](ID3D12GraphicsCommandList* list) {
                recorded = picture_->Record(list, *source, image, fov, light, ignored, test && test->load() > 0);
            }, ignored) && recorded;
        };
        drawn.under = &layer_;
    }

private:
    std::unique_ptr<render::Backdrop> picture_;
    render::GpuWork* gpu_ = nullptr;
    xr::Overlay layer_{};
};

}  // namespace ds2
