#include "ds2/vr_record.h"

#include <windows.h>
#include <tlhelp32.h>

#include <cmath>
#include <iterator>
#include <utility>

#include "core/json.h"
#include "ds2/smooth_projection.h"
#include "xr/convert.h"
#include "xr/tracked_body.h"

namespace ds2 {
namespace {

// Whether OBS runs. The list of processes is walked every three seconds until it is found, and from then on its own handle says
// when it ends: a walk takes milliseconds, and the window asks before each of its frames.
class Recorder {
public:
    Recorder() = default;
    Recorder(const Recorder&) = delete;
    ~Recorder() { Forget(); }

    bool Runs() {
        if (process_) {
            if (WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return true;
            Forget();
        }
        const auto now = GetTickCount64();
        if (now < again_at_) return false;
        again_at_ = now + 3000;
        const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (list == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof entry;
        for (BOOL more = Process32FirstW(list, &entry); more && !process_; more = Process32NextW(list, &entry)) {
            if (_wcsicmp(entry.szExeFile, L"obs64.exe") == 0) process_ = OpenProcess(SYNCHRONIZE, FALSE, entry.th32ProcessID);
        }
        CloseHandle(list);
        return process_ != nullptr;
    }

private:
    void Forget() {
        if (process_) CloseHandle(std::exchange(process_, nullptr));
    }
    HANDLE process_ = nullptr;
    std::uint64_t again_at_ = 0;
};

// The same place in the world, whatever the stick turned meanwhile.
core::Quat InWorld(const XrPosef& eye, float heading) { return core::Multiply(TurnYaw(-heading), xr::ToCore(eye).orientation); }

}  // namespace

void VrRecord::Open(ID3D12Device* device, ID3D12CommandQueue* queue, const xr::SessionPlan& plan,
                    std::function<void(const std::string&)> log) {
    Close();
    window_ = std::make_unique<render::RecordWindow>(
        device, queue, static_cast<DXGI_FORMAT>(plan.color_format), plan.eye_width, plan.eye_height,
        [recorder = std::make_shared<Recorder>()] { return (always && always->load() > 0) || recorder->Runs(); }, std::move(log), counts_);
}

void VrRecord::Look(const xr::StereoFrame& frame, float heading) {
    if (window_ && xr::Tracked(frame, true) && frame.display_time > 0)
        window_->Look(InWorld(frame.views[0].pose, heading), static_cast<double>(frame.display_time) * 1e-9, frame.view_epoch);
}

void VrRecord::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const xr::DrawnEyes& drawn, float heading,
                    const EyeLens& lens, float flat) {
    if (!window_ || (!(flat > 0) && !drawn.poses)) return;
    render::RecordPicture picture{flat};
    if (!(flat > 0)) {
        const auto& f = drawn.fov[0];
        picture.drawn = {InWorld((*drawn.poses)[0], heading), core::FrustumFromAngles(f.angleLeft, f.angleRight, f.angleDown, f.angleUp)};
        picture.eye = lens.fields[0];
    }
    window_->Copy(list, image, picture);
}

std::string VrRecord::Json() const {
    return core::Json().Add("open", counts_.open.load()).Add("copied", counts_.copied.load()).Add("skipped", counts_.skipped.load())
        .Add("drawn", counts_.drawn.load()).Add("late", counts_.late.load()).Add("pulled", counts_.pulled.load())
        .Add("work_us", counts_.work_us.load()).Text();
}

}  // namespace ds2
