#include "ds2/subtitles.h"

#include <windows.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <regex>
#include <string>

#include "core/json.h"
#include "decima/interface_texture.h"
#include "decima/tile_view.h"
#include "ds2/find.h"
#include "ds2/hud_capture.h"

namespace ds2 {
namespace {

const void* g_composite = nullptr;
std::mutex g_lock;
// Ordinary stops follow the host gate and drain outstanding copies. During process detach
// there must be no static destructor calling COM after the renderer has gone away.
struct InterfaceState {
    std::optional<InterfaceShot> offered, latest;
    ID3D12Resource* checked = nullptr;
    std::uint64_t composite = 0;
    HudCapture capture;
};
InterfaceState* g_interface = nullptr;

// Eight bits in each of four channels, alpha last, and big enough to hold a line of text.
bool Fit(ID3D12Resource* resource) {
    const auto desc = resource->GetDesc();
    switch (desc.Format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        break;
    default:
        return false;
    }
    return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Width >= 64 && desc.Height >= 64 &&
           desc.SampleDesc.Count == 1;
}

}  // namespace

void StartSubtitles(const live::Host& host) {
    g_interface = new InterfaceState;
    g_composite = Find(host, decima::tiles::kSignatures[5]);
    if (!decima::InterfaceKnown(g_composite)) host.log("subtitles: the interface of this build is not known, so there are none in the eyes");
}

bool ForgetInterface() {
    if (!g_interface) return true;
    const std::unique_lock lock(g_lock, std::try_to_lock);
    if (!lock) return false;
    g_interface->offered.reset();
    g_interface->latest.reset();
    g_interface->checked = nullptr;
    return true;
}

void StopSubtitles() {
    if (!g_interface) return;
    ForgetInterface();
    g_interface->capture.Stop();
    delete std::exchange(g_interface, nullptr);
}

bool InterfaceShot::OnDevice(ID3D12Device* device) const {
    Microsoft::WRL::ComPtr<IUnknown> expected, owner;
    return device && picture && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&expected))) &&
           SUCCEEDED(picture->GetDevice(IID_PPV_ARGS(&owner))) && expected == owner;
}

void OfferInterface(const void* texture) {
    if (!g_interface) return;
    const auto frame = decima::RenderFrame(g_composite);
    const auto read = frame ? decima::ReadInterface(texture, frame) : std::nullopt;
    if (read) OfferInterface(read->resource, static_cast<D3D12_RESOURCE_STATES>(read->home));
}

void OfferInterface(ID3D12Resource* picture, D3D12_RESOURCE_STATES state) {
    if (!g_interface || !picture) return;
    const std::lock_guard lock(g_lock);
    if (picture != g_interface->checked) {
        if (!Fit(picture)) return;
        g_interface->checked = picture;
    }
    g_interface->offered = g_interface->latest = InterfaceShot{picture, state, ++g_interface->composite};
}

std::optional<InterfaceShot> TakeInterface(bool& fresh) {
    fresh = false;
    if (!g_interface) return {};
    const std::lock_guard lock(g_lock);
    fresh = g_interface->offered.has_value();
    if (auto offered = std::exchange(g_interface->offered, std::nullopt)) return offered;
    return g_interface->latest;  // none offered this frame: the last one, which the game keeps drawing on its screen
}

void ServeHudPicture(const live::Presented& picture) {
    if (!g_interface) return;
    const auto ticket = g_interface->capture.wanted();
    if (!ticket) return;
    std::optional<InterfaceShot> shot;
    {
        const std::unique_lock lock(g_lock, std::try_to_lock);
        if (!lock) return;
        shot = g_interface->latest;
    }
    if (shot) g_interface->capture.Supply(ticket, picture, *shot);
}

bool HudCommand(std::string_view request, const wchar_t* folder, char* answer, std::size_t size) {
    if (request != "hud" && !request.starts_with("hud ")) return false;
    const std::string name(request.substr(std::min<std::size_t>(request.size(), 9)));
    const auto reply = [&](const std::string& text) {
        std::snprintf(answer, size, "%s", text.c_str());
        return true;
    };
    if (!request.starts_with("hud save ") || !std::regex_match(name, std::regex("[A-Za-z0-9_-]{1,40}")) || !folder) {
        return reply(core::Json().Add("ok", false).Add("why", "hud save NAME, of letters, digits, - and _").Text());
    }
    if (!g_interface) return reply(core::Json().Add("ok", false).Add("why", "no interface capture").Text());
    auto& capture = g_interface->capture;
    const auto ticket = [&] {
        const std::lock_guard lock(g_lock);
        return capture.Request(g_interface->composite);
    }();
    if (!ticket) return reply(core::Json().Add("ok", false).Add("why", "an earlier HUD copy is still pending").Text());
    std::unique_ptr<HudCapture::Copy> saving;
    for (const auto until = GetTickCount64() + 3000; !saving && GetTickCount64() < until; Sleep(10))
        saving = capture.Take(ticket);
    if (!saving) {
        capture.Cancel(ticket);
        return reply(core::Json().Add("ok", false).Add("why", "no new interface copy finished in time").Text());
    }
    if (!saving->error.empty()) return reply(core::Json().Add("ok", false).Add("why", saving->error).Text());
    const auto path = std::filesystem::path(folder) / (name + ".png");
    std::string error;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool saved = SUCCEEDED(com) && saving->snapshot->Save(path, error, true);
    if (SUCCEEDED(com)) CoUninitialize();
    if (!saved) return reply(core::Json().Add("ok", false).Add("why", error.empty() ? "COM did not start" : error).Text());
    const auto text = path.u8string();
    const auto desc = saving->source.picture->GetDesc();
    return reply(core::Json().Add("ok", true).Add("path", std::string(text.begin(), text.end()))
                     .Add("width", static_cast<std::uint64_t>(desc.Width)).Add("height", desc.Height)
                     .Add("format", static_cast<int>(desc.Format)).Add("state", static_cast<int>(saving->source.state))
                     .Add("composite", saving->source.composite).Text());
}

}  // namespace ds2
