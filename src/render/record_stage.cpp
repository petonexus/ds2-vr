#include "render/record_stage.h"

#include "RecordPS.h"
#include "RecordVS.h"

#include <dxgi1_4.h>

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

struct Constants {
    core::PictureMap map;
    float width, height, unused[2];
};
static_assert(sizeof(Constants) % 16 == 0);

// The stored bytes as they are: the headset's sRGB image already holds what a window shows.
DXGI_FORMAT Bytes(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

void ChangeLeft(ID3D12GraphicsCommandList* list, ID3D12Resource* eyes, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {eyes, 0, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::unique_ptr<RecordStage> RecordStage::Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, UINT width,
                                                 UINT height, std::string& error) {
    if (!device || !queue || !width || !height || Bytes(format) == DXGI_FORMAT_UNKNOWN) {
        error = "the headset's picture has a format that a window does not show";
        return nullptr;
    }
    std::unique_ptr<RecordStage> stage(new RecordStage);
    stage->queue_ = queue;
    stage->width_ = width;
    stage->height_ = height;
    if (!stage->OpenDevice(device, error) || !stage->OpenSlots(device, Bytes(format), error)) return nullptr;
    return stage;
}

bool RecordStage::OpenDevice(ID3D12Device* device, std::string& error) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) ||
        FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                 D3D11_SDK_VERSION, &device_, nullptr, &context_))) {
        error = "the graphics card gives no second device";
        return false;
    }
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    const D3D11_BUFFER_DESC constants{sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    if (FAILED(device_->CreateVertexShader(RecordVS, sizeof RecordVS, nullptr, &corners_)) ||
        FAILED(device_->CreatePixelShader(RecordPS, sizeof RecordPS, nullptr, &show_)) ||
        FAILED(device_->CreateSamplerState(&sampler, &sampler_)) || FAILED(device_->CreateBuffer(&constants, nullptr, &constants_))) {
        error = "the second device does not take the recording's shader";
        return false;
    }
    return true;
}

bool RecordStage::OpenSlots(ID3D12Device* device, DXGI_FORMAT format, std::string& error) {
    ComPtr<ID3D11Device1> reader;
    const D3D12_RESOURCE_DESC texture{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width_, height_, 1, 1, format, {1, 0},
                                      D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                      D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    bool made = SUCCEEDED(device_.As(&reader)) && SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copied_)));
    for (auto& slot : slots_) {
        HANDLE handle = nullptr;
        ComPtr<ID3D11Texture2D> opened;
        const D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
        made = made && SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &texture, D3D12_RESOURCE_STATE_COMMON,
                                                                 nullptr, IID_PPV_ARGS(&slot.written))) &&
               SUCCEEDED(device->CreateSharedHandle(slot.written.Get(), nullptr, GENERIC_ALL, nullptr, &handle)) &&
               SUCCEEDED(reader->OpenSharedResource1(handle, IID_PPV_ARGS(&opened))) &&
               SUCCEEDED(device_->CreateShaderResourceView(opened.Get(), nullptr, &slot.read)) &&
               SUCCEEDED(device_->CreateQuery(&query, &slot.left));
        if (handle) CloseHandle(handle);
    }
    if (!made) error = "the two devices do not share the eye's picture";
    return made;
}

bool RecordStage::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* eyes, const RecordPicture& picture) {
    if (filling_ || !list || !eyes) return false;
    const auto image = eyes->GetDesc();
    if (image.Width < width_ || image.Height < height_ || image.SampleDesc.Count != 1) return false;
    const UINT x = (static_cast<UINT>(image.Width) - width_) / 2, y = (image.Height - height_) / 2;  // the border, see SbsBlit
    const D3D12_BOX inside{x, y, 0, x + width_, y + height_, 1};
    for (auto& slot : slots_) {
        if (slot.use.load(std::memory_order_acquire) != Use::Free) continue;
        slot.picture = picture;
        slot.use = Use::Filling;
        filling_ = &slot;
        ChangeLeft(list, eyes, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const D3D12_TEXTURE_COPY_LOCATION from{eyes, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        const D3D12_TEXTURE_COPY_LOCATION to{slot.written.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, &inside);
        ChangeLeft(list, eyes, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        return true;
    }
    return false;
}

void RecordStage::Submitted(bool ran) {
    if (!filling_) return;
    auto& slot = *filling_;
    filling_ = nullptr;
    // Without its signal nobody knows when the copy is over, so that place is never used again.
    if (ran && FAILED(queue_->Signal(copied_.Get(), copies_ + 1))) return;
    if (ran) slot.copy = ++copies_;
    slot.use.store(ran ? Use::Ready : Use::Free, std::memory_order_release);
}

const RecordPicture* RecordStage::Newest() {
    const auto done = copied_->GetCompletedValue();
    if (done == UINT64_MAX || FAILED(device_->GetDeviceRemovedReason())) {
        lost_ = true;
        return nullptr;
    }
    Slot* newest = nullptr;
    for (auto& slot : slots_) {
        const auto use = slot.use.load(std::memory_order_acquire);
        if (use == Use::Leaving && context_->GetData(slot.left.Get(), nullptr, 0, 0) == S_OK) slot.use = Use::Free;
        if (use != Use::Ready || slot.copy > done) continue;
        if (newest && newest->copy > slot.copy) {
            slot.use = Use::Free;  // passed by before it was ever shown
            continue;
        }
        if (newest) newest->use = Use::Free;
        newest = &slot;
    }
    if (newest) {
        if (shown_) {
            context_->End(shown_->left.Get());
            shown_->use = Use::Leaving;
        }
        shown_ = newest;
        shown_->use = Use::Shown;
    }
    return shown_ ? &shown_->picture : nullptr;
}

bool RecordStage::Draw(ID3D11Texture2D* texture, POINT corner, UINT width, UINT height, const core::PictureMap& map) {
    ComPtr<ID3D11RenderTargetView> target;
    if (!shown_ || !texture || FAILED(device_->CreateRenderTargetView(texture, nullptr, &target))) return false;
    const Constants constants{map, static_cast<float>(width_), static_cast<float>(height_), {}};
    context_->UpdateSubresource(constants_.Get(), 0, nullptr, &constants, 0, 0);
    const D3D11_VIEWPORT viewport{static_cast<float>(corner.x), static_cast<float>(corner.y), static_cast<float>(width),
                                  static_cast<float>(height), 0, 1};
    context_->RSSetViewports(1, &viewport);
    context_->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(corners_.Get(), nullptr, 0);
    context_->PSSetShader(show_.Get(), nullptr, 0);
    context_->PSSetShaderResources(0, 1, shown_->read.GetAddressOf());
    context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    context_->PSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    context_->Draw(3, 0);
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    return true;
}

void RecordStage::WaitForCopies() {
    const auto last = copies_.load();
    if (copied_ && last && copied_->GetCompletedValue() < last) copied_->SetEventOnCompletion(last, nullptr);
}

}  // namespace render
