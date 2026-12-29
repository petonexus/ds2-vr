// The steady window that a recording takes instead of the game's own: when it is there, and what the session tells it.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "ds2/eyes.h"
#include "render/record_window.h"
#include "xr/session.h"

namespace ds2 {

class VrRecord {
public:
    // "set record.window 1" on the development host opens it with no recorder running.
    static inline const std::atomic<double>* always = nullptr;

    // From the session's start to its end. The window itself comes and goes with OBS.
    void Open(ID3D12Device* device, ID3D12CommandQueue* queue, const xr::SessionPlan& plan, std::function<void(const std::string&)> log);
    void Close() { window_.reset(); }

    // On the session's thread. `heading` is where the stick has turned the player to, in degrees, when that goes smoothly. A snap
    // is a cut, so it is not told.
    void Look(const xr::StereoFrame& frame, float heading);
    // The image that the headset gets, as `drawn` says that it was drawn, or a flat picture of the shape `flat`.
    void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const xr::DrawnEyes& drawn, float heading, const EyeLens& lens,
              float flat);
    void Submitted(bool ran) { if (window_) window_->Submitted(ran); }
    std::string Json() const;  // from any thread

private:
    render::RecordWindow::Counts counts_;
    std::unique_ptr<render::RecordWindow> window_;
};

}  // namespace ds2
