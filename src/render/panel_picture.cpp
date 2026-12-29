#include "render/panel_picture.h"

#include <algorithm>
#include <cmath>

#include "imgui.h"
#include "imgui_impl_dx12.h"

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

// Lists that may wait on the GPU, each with a vertex buffer of its own in the renderer. GpuWork lets six.
constexpr int kFramesInFlight = 6;
// ImGui makes one texture for its font atlas, and a second when the atlas grows, until the first is unused.
constexpr UINT kTextures = 64;

bool Supports(ID3D12Device* device, DXGI_FORMAT format, D3D12_FORMAT_SUPPORT1 capability) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) &&
           (support.Support1 & capability) == capability;
}

// The format an image of this one can have been made with, so it can be viewed as this one. Unknown for any other.
DXGI_FORMAT Backing(DXGI_FORMAT target) {
    switch (target) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool Encoded(DXGI_FORMAT target) { return target == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || target == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; }

bool SameDevice(ID3D12Device* device, ID3D12Resource* resource) {
    ComPtr<IUnknown> wanted, actual;
    return SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&wanted))) &&
           SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&actual))) && wanted.Get() == actual.Get();
}

// What an sRGB code means as light, from 0 to 1.
float Light(float code) { return code <= 0.04045f ? code / 12.92f : std::pow((code + 0.055f) / 1.055f, 2.4f); }

// The ImGui context that the renderer's calls work in, for as long as this lives; then the one before it again.
class Current {
public:
    explicit Current(ImGuiContext* context) : before_(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(context); }
    ~Current() { ImGui::SetCurrentContext(before_); }
    Current(const Current&) = delete;
    Current& operator=(const Current&) = delete;

private:
    ImGuiContext* before_;
};

// Applies `change` to the red, green and blue of every vertex of the draw data, in order. The alpha is not a colour.
template <typename Change>
void ForColours(ImDrawData* draw, Change change) {
    for (ImDrawList* list : draw->CmdLists) {
        for (ImDrawVert& vertex : list->VtxBuffer) {
            vertex.col = (vertex.col & IM_COL32_A_MASK) | change(vertex.col);
        }
    }
}

}  // namespace

std::unique_ptr<PanelPicture> PanelPicture::Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format,
                                                   ImGuiContext* context, std::string& error) {
    if (!device || !queue || !context) {
        error = "the panel's picture needs a device, a queue and a layout";
        return nullptr;
    }
    if (Backing(format) == DXGI_FORMAT_UNKNOWN ||
        !Supports(device, format, D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE)) {
        error = "unsupported format of the panel's image";
        return nullptr;
    }
    const Current current(context);
    if (ImGui::GetIO().BackendRendererUserData) {
        error = "the panel's layout already has a renderer";
        return nullptr;
    }

    std::unique_ptr<PanelPicture> picture(new PanelPicture);
    picture->device_ = device;
    picture->queue_ = queue;
    picture->context_ = context;
    picture->format_ = format;
    picture->encoded_ = Encoded(format);
    const D3D12_DESCRIPTOR_HEAP_DESC textures{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTextures, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    const D3D12_DESCRIPTOR_HEAP_DESC target{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    if (FAILED(device->CreateDescriptorHeap(&textures, IID_PPV_ARGS(&picture->textures_))) ||
        FAILED(device->CreateDescriptorHeap(&target, IID_PPV_ARGS(&picture->target_)))) {
        error = "the device did not create the panel's descriptors";
        return nullptr;
    }
    picture->step_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (UINT place = kTextures; place-- > 0;) picture->free_.push_back(place);  // the first place goes out first
    for (unsigned code = 0; code < picture->light_.size(); ++code) {
        picture->light_[code] = static_cast<std::uint8_t>(std::lround(255 * Light(static_cast<float>(code) / 255)));
    }

    ImGui_ImplDX12_InitInfo info;
    info.Device = device;
    info.CommandQueue = queue;
    info.NumFramesInFlight = kFramesInFlight;
    info.RTVFormat = format;
    info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    info.UserData = picture.get();
    info.SrvDescriptorHeap = picture->textures_.Get();
    info.SrvDescriptorAllocFn = Allocate;
    info.SrvDescriptorFreeFn = Free;
    ImGui_ImplDX12_Init(&info);
    picture->joined_ = true;  // from here the destructor takes the renderer out again
    if (!ImGui_ImplDX12_CreateDeviceObjects()) {
        error = "ImGui's renderer did not create its pipeline";
        return nullptr;
    }
    return picture;
}

PanelPicture::~PanelPicture() {
    if (!joined_) return;
    const Current current(context_);
    ImGui_ImplDX12_Shutdown();
}

void PanelPicture::Allocate(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    auto& self = *static_cast<PanelPicture*>(info->UserData);
    UINT place = 0;  // the first again when all are taken: a wrong texture, not a crash. ImGui never asks for so many.
    if (!self.free_.empty()) {
        place = self.free_.back();
        self.free_.pop_back();
    }
    *cpu = self.textures_->GetCPUDescriptorHandleForHeapStart();
    cpu->ptr += static_cast<SIZE_T>(place) * self.step_;
    *gpu = self.textures_->GetGPUDescriptorHandleForHeapStart();
    gpu->ptr += static_cast<UINT64>(place) * self.step_;
}

void PanelPicture::Free(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
    auto& self = *static_cast<PanelPicture*>(info->UserData);
    const auto place = static_cast<UINT>((cpu.ptr - self.textures_->GetCPUDescriptorHandleForHeapStart().ptr) / self.step_);
    if (std::find(self.free_.begin(), self.free_.end(), place) == self.free_.end()) self.free_.push_back(place);
}

bool PanelPicture::Warm(ImDrawData* draw, std::string& error) {
    if (!draw) {
        error = "the panel has no draw data to warm";
        return false;
    }
    const Current current(context_);
    // What RenderDrawData does first with every texture that is not up to date, and the only part of it that waits.
    if (draw->Textures) {
        for (ImTextureData* texture : *draw->Textures) {
            if (texture->Status != ImTextureStatus_OK) ImGui_ImplDX12_UpdateTexture(texture);
        }
    }
    return true;
}

bool PanelPicture::Record(ID3D12GraphicsCommandList* list, ImDrawData* draw, ID3D12Resource* image, std::string& error) {
    if (!list || !draw || !image || !SameDevice(device_.Get(), image)) {
        error = "the panel's draw data and image must be on the picture's device";
        return false;
    }
    const auto target = image->GetDesc();
    if (target.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || target.DepthOrArraySize != 1 || target.MipLevels != 1 ||
        target.SampleDesc.Count != 1 || target.SampleDesc.Quality ||
        (target.Format != format_ && target.Format != Backing(format_)) || !(target.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
        error = "the headset did not supply an image the panel can be drawn on";
        return false;
    }
    // The renderer sets the viewport to the display size, to the pixel, so any other size would crop or stretch the panel.
    const int wide = static_cast<int>(draw->DisplaySize.x * draw->FramebufferScale.x + 0.5f);
    const int high = static_cast<int>(draw->DisplaySize.y * draw->FramebufferScale.y + 0.5f);
    if (wide <= 0 || high <= 0 || static_cast<UINT64>(wide) != target.Width || static_cast<UINT64>(high) != target.Height) {
        error = "the panel's layout is not the size of the image";
        return false;
    }

    const Current current(context_);
    ID3D12DescriptorHeap* shaders[]{textures_.Get()};
    list->SetDescriptorHeaps(1, shaders);
    // The view is read as it is set, so the one place serves every image.
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = format_;
    view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const auto handle = target_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(image, &view, handle);
    list->OMSetRenderTargets(1, &handle, FALSE, nullptr);
    const float clear[4]{};
    list->ClearRenderTargetView(handle, clear, 0, nullptr);

    // ImGui's colours are sRGB codes, and a sRGB image encodes what is written to it, so they go in as light. The vertices
    // are the layout's own and may be drawn again, so what they held is put back.
    if (encoded_) {
        colours_.clear();
        ForColours(draw, [&](ImU32 colour) {
            colours_.push_back(colour);
            const auto light = [&](int shift) { return static_cast<ImU32>(light_[(colour >> shift) & 0xff]) << shift; };
            return light(IM_COL32_R_SHIFT) | light(IM_COL32_G_SHIFT) | light(IM_COL32_B_SHIFT);
        });
    }
    ImGui_ImplDX12_RenderDrawData(draw, list);
    if (encoded_) {
        auto kept = colours_.begin();
        ForColours(draw, [&](ImU32) { return *kept++ & ~IM_COL32_A_MASK; });
    }
    return true;
}

}  // namespace render
