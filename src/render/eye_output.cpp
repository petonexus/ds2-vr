#include "render/eye_output.h"

#include <wrl/client.h>

#include <array>

using Microsoft::WRL::ComPtr;

namespace render {
namespace {

// The name under which the game's picture keeps ours.
struct __declspec(uuid("0f6f1a53-6f0e-4b0b-8f0c-4f3c1f0b7a92")) EyeName;  // a new one whenever what is made below changes
constexpr const GUID& kEye = __uuidof(EyeName);

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* picture, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {picture, 0, from, to};  // of a depth picture, the depth alone
    return barrier;
}

// The depth of a picture with a stencil can be copied to a picture of plain numbers, and read from there.
DXGI_FORMAT Plain(DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R32G8X24_TYPELESS || format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT ? DXGI_FORMAT_R32_FLOAT : format;
}

// As wide as the whole without what is left of the eye, so that an eye drawn smaller fits too.
ID3D12Resource* Own(ID3D12Resource* whole, const EyePlace& place, bool output, std::string& why) {
    auto desc = whole->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 || !place.width || !place.height ||
        place.left >= desc.Width || place.width > desc.Width - place.left || place.height > desc.Height ||
        (output && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))) {
        why = "the game's picture has no room for an eye";
        return nullptr;
    }
    ComPtr<IUnknown> kept;
    UINT size = sizeof(IUnknown*);
    if (SUCCEEDED(whole->GetPrivateData(kEye, &size, kept.GetAddressOf())) && kept) {
        ComPtr<ID3D12Resource> known;
        if (SUCCEEDED(kept.As(&known))) {
            const auto has = known->GetDesc();
            // The game keeps it alive. A smaller one may still be in use by the GPU, so it is not replaced.
            if (has.Width >= place.width && has.Height >= place.height) return known.Get();
        }
        why = "the game's picture already has a smaller eye";
        return nullptr;
    }
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Resource> made;
    desc.Width = (desc.Width + 15) / 2;
    if (desc.Width < place.width) desc.Width = place.width;
    desc.MipLevels = desc.DepthOrArraySize = 1;
    desc.Alignment = 0;
    desc.Format = Plain(desc.Format);
    // (the motion of an eye is written by SkyMotion, not copied)
    desc.Flags = output || desc.Format == DXGI_FORMAT_R16G16_FLOAT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(whole->GetDevice(IID_PPV_ARGS(&device))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                               output ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : kEyeInputState, nullptr, IID_PPV_ARGS(&made))) ||
        FAILED(whole->SetPrivateDataInterface(kEye, made.Get()))) {
        why = "no picture for the eye";
        return nullptr;
    }
    made->SetName(L"ds2vr eye");
    return made.Get();
}

void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* from, D3D12_RESOURCE_STATES from_state, const D3D12_BOX& box,
          ID3D12Resource* to, D3D12_RESOURCE_STATES to_state, UINT left, EyeSource hint = {}) {
    // The motion and hint copies are independent. Their transitions fit in the same two batches as motion alone.
    std::array<D3D12_RESOURCE_BARRIER, 4> barriers;
    UINT count = 0;
    const auto change = [&](ID3D12Resource* image, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        if (before != after) barriers[count++] = Change(image, before, after);
    };
    change(from, from_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    change(to, to_state, D3D12_RESOURCE_STATE_COPY_DEST);
    if (hint.eye) {
        change(hint.whole, hint.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        change(hint.eye, kEyeInputState, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    list->ResourceBarrier(count, barriers.data());
    D3D12_TEXTURE_COPY_LOCATION source{}, target{};
    source.pResource = from;
    target.pResource = to;
    list->CopyTextureRegion(&target, left, 0, 0, &source, &box);
    if (hint.eye) {
        source.pResource = hint.whole;
        target.pResource = hint.eye;
        list->CopyTextureRegion(&target, 0, 0, 0, &source, &box);
    }
    for (UINT i = 0; i < count; ++i) std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
    list->ResourceBarrier(count, barriers.data());
}

}  // namespace

ID3D12Resource* EyeOutput(ID3D12Resource* whole, const EyePlace& place, std::string& why) { return Own(whole, place, true, why); }
ID3D12Resource* EyeInput(ID3D12Resource* whole, const EyePlace& place, std::string& why) { return Own(whole, place, false, why); }
ID3D12Resource* EyeHint(ID3D12Resource* whole, const EyePlace& place, UINT width, UINT height, D3D12_RESOURCE_STATES state,
                        std::string& why) {
    constexpr auto both = D3D12_RESOURCE_STATES(kEyeInputState | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (!whole || (state != both && state != kEyeInputState && state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE &&
                   state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS && state != D3D12_RESOURCE_STATE_COMMON)) return nullptr;
    const auto desc = whole->GetDesc();
    if (desc.Format != DXGI_FORMAT_R8_UNORM || desc.Width != width || desc.Height != height ||
        desc.DepthOrArraySize != 1 || desc.MipLevels != 1 || desc.SampleDesc.Count != 1) return nullptr;
    return EyeInput(whole, place, why);
}

void PutInPlace(ID3D12GraphicsCommandList* list, ID3D12Resource* eye, ID3D12Resource* whole, const EyePlace& place,
                D3D12_RESOURCE_STATES state) {
    Copy(list, eye, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, {0, 0, 0, place.width, place.height, 1}, whole, state, place.left);
}

void TakeFromPlace(ID3D12GraphicsCommandList* list, const EyePlace& place, EyeSource motion, EyeSource hint) {
    const D3D12_BOX box{place.left, 0, 0, place.left + place.width, place.height, 1};
    Copy(list, motion.whole, motion.state, box, motion.eye, kEyeInputState, 0, hint);
}

}  // namespace render
