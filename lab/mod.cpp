// A mod for the stand-in game that does what the real one will: it opens a VR session on the game's own device, shows
// the room to both eyes while the game draws its flat picture, and can be swapped at any moment.
// LAB_MOD_COLOUR is the colour of the column in front of the player, so pictures tell the versions apart.
#include <windows.h>

#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include "core/json.h"
#include "core/live.h"
#include "game.h"
#include "live_contract.h"
#include "render/gpu_work.h"
#include "render/snapshot.h"
#include "room.h"

namespace {

const live::Host* g_host = nullptr;
const std::atomic<double>*g_column_width = nullptr, *g_raise = nullptr;
std::atomic<bool> g_fault = false;

// The frame thread owns only the GPU copy. The requesting thread waits for that copy
// and encodes the PNGs. A late frame cannot complete a subsequent request.
struct Request {
    explicit Request(bool flat_only) : screen_only(flat_only) {}
    ~Request() { if (ready) CloseHandle(ready); }
    const bool screen_only;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::unique_ptr<render::Snapshot> left, right, flat;
    std::string error;

    bool Save(const std::string& name) {
        const std::filesystem::path folder = g_host->folder;
        if (!error.empty()) return false;
        if (!screen_only && (!left->Save(folder / (name + "_left.png"), error) ||
                             !right->Save(folder / (name + "_right.png"), error))) return false;
        return flat->Save(folder / (name + "_screen.png"), error);
    }
};
std::atomic<std::shared_ptr<Request>> g_shot;

class Vr {
public:
    static std::unique_ptr<Vr> Open(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error) {
        std::unique_ptr<Vr> vr(new Vr);
        vr->device_ = device;
        if (!(vr->runtime_ = xr::Runtime::Open("ds2vr lab mod", error)) ||
            !(vr->work_ = render::GpuWork::Create(device, queue, error)) ||
            !(vr->session_ = xr::Session::Open(*vr->runtime_, device, queue, error)) ||
            !(vr->touch_ = xr::TouchInput::Open(xr::LoaderInputApi(), vr->runtime_->instance(), vr->session_->handle(),
                                                vr->session_->space(), error)) ||
            !(vr->scene_ = lab::Scene::Create(device, vr->session_->plan(), error))) {
            return nullptr;
        }
        return vr;
    }

    // The session ends as the runtime wants it, unless the runtime takes too long. Then the GPU has to be done before
    // what it uses can go.
    ~Vr() {
        if (session_) {
            session_->RequestExit();
            std::string error;
            for (const ULONGLONG start = GetTickCount64(); session_->Poll(error) && GetTickCount64() - start < 2000;) {
                if (!session_->running()) {
                    Sleep(1);
                } else if (!session_->RunFrame([](const xr::StereoFrame&) { return false; }, error)) {
                    break;
                }
            }
        }
        if (work_) work_->Wait();
        touch_.reset();
        session_.reset();
    }

    bool Frame(ID3D12Resource* screen, std::string& error) {
        if (!session_->Poll(error)) return false;
        if (!session_->running()) return true;
        return session_->RunFrame([&](const xr::StereoFrame& frame) { return Draw(frame, screen); }, error);
    }

private:
    Vr() = default;

    bool Draw(const xr::StereoFrame& frame, ID3D12Resource* screen) {
        std::string error;
        if (!touch_->Update(frame.display_time, controllers_, error)) return false;
        std::vector<lab::Box> boxes = lab::Room();
        lab::AddHands(controllers_, boxes);
        const float width = static_cast<float>(*g_column_width);
        boxes.push_back({{{}, {0, 1.5f, -3}}, {width, 3, width}, LAB_MOD_COLOUR});

        const auto shot = g_shot.exchange(nullptr);
        const bool drawn = work_->Run(
            [&](ID3D12GraphicsCommandList* list) {
                scene_->Draw(list, frame, boxes);
                if (!shot) return;
                constexpr auto kEye = D3D12_RESOURCE_STATE_RENDER_TARGET, kScreen = D3D12_RESOURCE_STATE_PRESENT;
                if (!shot->screen_only) {
                    shot->left = render::Snapshot::Record(device_, list, frame.image, 0, kEye, error);
                    shot->right = render::Snapshot::Record(device_, list, frame.image, 1, kEye, error);
                }
                shot->flat = render::Snapshot::Record(device_, list, screen, 0, kScreen, error);
            },
            error);
        if (shot) {
            work_->Wait();
            if (!drawn || !shot->flat || (!shot->screen_only && (!shot->left || !shot->right))) {
                shot->error = error.empty() ? "incomplete GPU readback" : error;
            }
            SetEvent(shot->ready);
        }
        return drawn;
    }

    ID3D12Device* device_ = nullptr;
    std::unique_ptr<xr::Runtime> runtime_;
    std::unique_ptr<render::GpuWork> work_;
    std::unique_ptr<lab::Scene> scene_;
    std::unique_ptr<xr::Session> session_;
    std::unique_ptr<xr::TouchInput> touch_;
    xr::ControllerFrame controllers_;
};

Vr* g_vr = nullptr;  // never destroyed by the DLL's own end: only Stop may touch the session
bool g_gave_up = false;

int* volatile g_nowhere = nullptr;

void OnFrame(live::Original<void(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource*)>& original, ID3D12Device* device,
             ID3D12CommandQueue* queue, ID3D12Resource* screen) {
    original(device, queue, screen);
    g_host->frame();
    if (g_fault) *g_nowhere = 1;
    if (g_gave_up) return;
    std::string error;
    if (!g_vr) g_vr = Vr::Open(device, queue, error).release();
    if (!g_vr || !g_vr->Frame(screen, error)) {
        g_gave_up = true;
        g_host->log(("no VR: " + error).c_str());
    }
}

float OnHeadHeight(live::Original<float(float)>& original, float metres) {
    return original(metres + static_cast<float>(*g_raise));
}

bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
    g_gave_up = false;
    g_column_width = host.value("column.width", 0.6);
    g_raise = host.value("head.raise", 0);
    const HMODULE game = GetModuleHandleW(nullptr);
    if (live::Hook<OnFrame>::Set(host, reinterpret_cast<void*>(GetProcAddress(game, fakegame::kFrame))) &&
        live::Hook<OnHeadHeight>::Set(host, reinterpret_cast<void*>(GetProcAddress(game, fakegame::kHeadHeight)))) {
        return true;
    }
    std::snprintf(why, size, "this is not the stand-in game");
    return false;
}

void Stop() {
    delete g_vr;
    g_vr = nullptr;
    g_shot.store(nullptr);
}

// shot <name> saves both eyes and the screen. screen <name> needs only the flat image.
bool Command(const char* request, char* answer, std::size_t size) {
    const std::string_view text = request;
    if (text == "fault") {
        g_fault = true;
        std::snprintf(answer, size, "{\"ok\": true}");
        return true;
    }
    const bool flat = text.starts_with("screen ");
    if (!flat && !text.starts_with("shot ")) return false;
    const std::string name(text.substr(flat ? 7 : 5));
    const auto shot = std::make_shared<Request>(flat);
    std::string error;
    if (name.empty() || name.find_first_of("\\/:<>\"|?*") != std::string::npos) {
        error = "invalid picture name";
    } else if (!shot->ready) {
        error = "cannot create a picture event";
    } else {
        g_shot.store(shot);
        if (WaitForSingleObject(shot->ready, 10000) != WAIT_OBJECT_0) {
            g_shot.store(nullptr);  // Host::Ask serializes commands, including after a timeout.
            error = "no frame was shown to the headset in time";
        } else {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (!shot->Save(name)) error = shot->error;
            if (SUCCEEDED(com)) CoUninitialize();
        }
    }
    const auto result = core::Json().Add("ok", error.empty()).Add("why", error).Text();
    std::snprintf(answer, size, "%s", result.c_str());
    return true;
}

constexpr live::Mod kMod{&Start, &Stop, &Command};

}  // namespace

extern "C" __declspec(dllexport) const live::Mod* ds2vr_mod(std::uint32_t contract) {
    return contract == kLiveContract ? &kMod : nullptr;
}
