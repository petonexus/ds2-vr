// The stand-in alone loads this DLL. It captures its actual D3D12 backbuffer and submits one SBS texture to both eyes.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <string_view>

#include "core/json.h"
#include "core/live.h"
#include "game.h"
#include "live_contract.h"
#include "render/gpu_work.h"
#include "render/present_copy.h"
#include "render/sbs_blit.h"
#include "xr/session.h"

namespace {

const live::Host* g_host = nullptr;
std::atomic<std::uint64_t> g_request = 0, g_submitted = 0;
std::atomic<UINT> g_width = 0, g_height = 0, g_format = 0;
std::atomic<UINT> g_eye_width = 0, g_eye_height = 0, g_eye_format = 0;
std::atomic<bool> g_failed = false, g_close = false, g_closed = false;

struct Source {
    std::unique_ptr<render::PresentCopy> copy;
    std::unique_ptr<render::SbsSource> view;
    std::uint64_t request = 0;
    DXGI_SWAP_CHAIN_DESC1 description{};
};

class Fixture {
public:
    static std::unique_ptr<Fixture> Open(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error) {
        std::unique_ptr<Fixture> fixture(new Fixture);
        fixture->device_ = device;
        fixture->queue_ = queue;
        if (!(fixture->runtime_ = xr::Runtime::Open("ds2vr presentation SBS fixture", error)) ||
            !(fixture->work_ = render::GpuWork::Create(device, queue, error)) ||
            !(fixture->session_ = xr::Session::Open(*fixture->runtime_, device, queue, error))) return {};
        const auto& plan = fixture->session_->plan();
        fixture->blit_ = render::SbsBlit::Create(device, static_cast<DXGI_FORMAT>(plan.color_format),
                                                plan.eye_width, plan.eye_height, error);
        if (!fixture->blit_) return {};
        g_eye_width = plan.eye_width;
        g_eye_height = plan.eye_height;
        g_eye_format = static_cast<UINT>(plan.color_format);
        return fixture;
    }

    ~Fixture() {
        if (session_) {
            session_->RequestExit();
            std::string error;
            for (const auto start = GetTickCount64(); session_->Poll(error) && GetTickCount64() - start < 2000;) {
                if (!session_->running()) Sleep(1);
                else if (!session_->RunFrame([](const xr::StereoFrame&) { return false; }, error)) break;
            }
        }
        if (work_) work_->Wait();
        // If the producer could not signal the fence, leave its resources in the stand-in process until it exits.
        if (pending_ && !pending_->copy->CanDiscard()) {
            const auto deadline = GetTickCount64() + 1500;
            while (!pending_->copy->CanDiscard() && GetTickCount64() < deadline) Sleep(1);
            if (!pending_->copy->CanDiscard()) pending_.release();
        }
        session_.reset();
    }

    bool Frame(ID3D12Resource* backbuffer, std::string& error) {
        if (!session_->Poll(error)) return false;
        if (!pending_ && (!active_ || active_->request != g_request) && g_request != 0) {
            pending_ = Capture(backbuffer, g_request.load(), error);
            if (!pending_ || !error.empty()) return false;
        }
        if (pending_ && pending_->copy->Ready()) {
            const auto transfer = render::SbsTransferForColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
            pending_->view = blit_->Bind(pending_->copy->texture(), *transfer, error);
            if (!pending_->view) return false;
            work_->Wait();  // this fixture retires the old read on the same direct queue before replacing its SRV
            active_ = std::move(pending_);
        }
        if (!session_->running()) return true;

        bool drew = false;
        if (!session_->RunFrame([&](const xr::StereoFrame& frame) {
            if (!active_) return false;
            const bool queued = work_->Run([&](ID3D12GraphicsCommandList* list) {
                drew = blit_->Record(list, *active_->view, frame.image, error);
            }, error);
            return queued && drew;
        }, error) || !error.empty()) return false;
        if (drew && active_ && g_submitted != active_->request) {
            g_width = active_->description.Width;
            g_height = active_->description.Height;
            g_format = static_cast<UINT>(active_->description.Format);
            g_submitted = active_->request;
        }
        return true;
    }

private:
    std::unique_ptr<Source> Capture(ID3D12Resource* backbuffer, std::uint64_t request, std::string& error) const {
        const auto desc = backbuffer->GetDesc();
        auto source = std::make_unique<Source>();
        source->request = request;
        source->description.Width = static_cast<UINT>(desc.Width);
        source->description.Height = desc.Height;
        source->description.Format = desc.Format;
        source->description.SampleDesc = desc.SampleDesc;
        HRESULT result{};
        source->copy = render::PresentCopy::Create(device_, queue_, source->description, result);
        if (!source->copy) {
            error = "the fixture did not allocate the presentation copy: " + std::to_string(result);
            return nullptr;
        }
        result = source->copy->Submit(backbuffer);
        if (FAILED(result)) error = "the fixture did not submit the presentation copy: " + std::to_string(result);
        return source;
    }

    ID3D12Device* device_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr;
    std::unique_ptr<xr::Runtime> runtime_;
    std::unique_ptr<xr::Session> session_;
    std::unique_ptr<render::GpuWork> work_;
    std::unique_ptr<render::SbsBlit> blit_;
    std::unique_ptr<Source> pending_, active_;
};

// The fixture is retired by the frame thread or Stop, outside the Windows loader lock.
Fixture* g_fixture = nullptr;

void Retire() {
    delete g_fixture;
    g_fixture = nullptr;
    g_closed = true;
}

void OnFrame(live::Original<void(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource*)>& original, ID3D12Device* device,
             ID3D12CommandQueue* queue, ID3D12Resource* backbuffer) {
    original(device, queue, backbuffer);
    g_host->frame();
    if (g_close) {
        if (!g_closed) Retire();
        return;
    }
    if (g_failed) return;
    std::string error;
    if (!g_fixture) g_fixture = Fixture::Open(device, queue, error).release();
    if (!g_fixture || !g_fixture->Frame(backbuffer, error)) {
        g_failed = true;
        g_host->log(error.c_str());
    }
}

bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
    const auto place = GetProcAddress(GetModuleHandleW(nullptr), fakegame::kFrame);
    if (place && live::Hook<OnFrame>::Set(host, reinterpret_cast<void*>(place))) return true;
    std::snprintf(why, size, "the SBS fixture requires the stand-in's GameFrame export");
    return false;
}

void Stop() { Retire(); }

bool Command(const char* request, char* answer, std::size_t size) {
    const std::string_view text(request);
    core::Json out;
    if (text == "sbs next") {
        out.Add("ok", !g_failed.load()).Add("requested", g_failed ? g_request.load() : ++g_request);
    } else if (text == "sbs close") {
        g_close = true;
        out.Add("ok", true);
    } else if (text == "sbs status") {
        const auto submitted = g_submitted.load();
        out.Add("ok", !g_failed.load()).Add("submitted", submitted).Add("closed", g_closed.load())
            .Add("width", g_width.load()).Add("height", g_height.load()).Add("format", g_format.load())
            .Add("eye_width", g_eye_width.load()).Add("eye_height", g_eye_height.load()).Add("eye_format", g_eye_format.load());
    } else {
        return false;
    }
    std::snprintf(answer, size, "%s", out.Text().c_str());
    return true;
}

constexpr live::Mod kMod{&Start, &Stop, &Command};

}  // namespace

extern "C" __declspec(dllexport) const live::Mod* ds2vr_mod(std::uint32_t contract) {
    return contract == kLiveContract ? &kMod : nullptr;
}
