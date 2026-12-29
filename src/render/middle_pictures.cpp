#include "render/middle_pictures.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "render/eye_output.h"

using Microsoft::WRL::ComPtr;

namespace render {
namespace {

// The name under which the game's picture keeps ours. One of another size stays beside it: the card may still read it.
GUID NameOf(unsigned number, UINT width, UINT height) {
    return {0x3a1c7f52, static_cast<unsigned short>(0x90de ^ width), static_cast<unsigned short>(0x4b63 ^ height), {0xa7, 0x15, 0x6e, 0x2b, 0x0d, 0x94, 0xc8, static_cast<unsigned char>(number)}};
}

ID3D12Resource* Own(ID3D12Resource* whole, unsigned name, DXGI_FORMAT format, UINT width, UINT height, bool output, std::string& why, bool written = false) {
    const auto key = NameOf(name, width, height);
    ComPtr<IUnknown> kept;
    UINT size = sizeof(IUnknown*);
    if (SUCCEEDED(whole->GetPrivateData(key, &size, kept.GetAddressOf())) && kept) {
        ComPtr<ID3D12Resource> known;
        if (SUCCEEDED(kept.As(&known))) {
            const auto has = known->GetDesc();
            if (has.Width == width && has.Height == height && has.Format == format) return known.Get();
        }
        why = "the game's picture already has a middle of another kind";
        return nullptr;
    }
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width, desc.Height = height;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = output || written ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Resource> made;
    if (FAILED(whole->GetDevice(IID_PPV_ARGS(&device))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                               output ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : kEyeInputState, nullptr, IID_PPV_ARGS(&made))) ||
        FAILED(whole->SetPrivateDataInterface(key, made.Get()))) {
        why = "no picture for the middle";
        return nullptr;
    }
    made->SetName(L"ds2vr middle");
    return made.Get();
}

}  // namespace

std::optional<MiddlePicture> MiddleOfEye(ID3D12Resource* picture, ID3D12Resource* motion, ID3D12Resource* hint, unsigned eye, UINT width,
                                         UINT height, UINT full_width, UINT full_height, std::string& why) {
    MiddlePicture made{};
    made.motion = Own(picture, 3 * eye, motion->GetDesc().Format, width, height, false, why);
    if (made.motion) made.output = Own(picture, 3 * eye + 1, picture->GetDesc().Format, full_width, full_height, true, why);
    if (made.output && hint) made.hint = Own(picture, 3 * eye + 2, hint->GetDesc().Format, width, height, false, why);
    if (!made.output || (hint && !made.hint)) return {};
    return made;
}

namespace {
constexpr unsigned kLarger = 8, kRough = 10, kPartHint = 12, kPartMotion = 13;  // names after those of MiddleOfEye, which has three for each eye
}
ID3D12Resource* LargerEye(ID3D12Resource* picture, unsigned eye, UINT width, UINT height, std::string& why) {
    return Own(picture, kLarger + eye, picture->GetDesc().Format, width, height, true, why);
}
ID3D12Resource* RoughStops(ID3D12Resource* picture, UINT width, UINT height, std::string& why) {
    return Own(picture, kRough, DXGI_FORMAT_R16_FLOAT, width, height, true, why);
}
std::optional<MiddlePicture> PartInput(ID3D12Resource* picture, ID3D12Resource* motion, ID3D12Resource* hint, UINT width, UINT height, std::string& why) {
    MiddlePicture made{};
    made.motion = Own(picture, kPartMotion, motion->GetDesc().Format, width, height, false, why, true);  // (part_motion.h)
    if (made.motion && hint) made.hint = Own(picture, kPartHint, hint->GetDesc().Format, width, height, false, why);
    return made.motion && (made.hint || !hint) ? std::optional(made) : std::nullopt;
}
void LetGo(ID3D12Resource* picture, UINT width, UINT height) {
    for (const auto name : {kLarger, kLarger + 1, kRough, kPartMotion, kPartHint}) picture->SetPrivateDataInterface(NameOf(name, width, height), nullptr);
}

void TakeMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* whole, D3D12_RESOURCE_STATES state, const MiddlePlace& place,
                ID3D12Resource* part) {
    std::array<D3D12_RESOURCE_BARRIER, 2> barriers{};
    UINT count = 0;
    const auto change = [&](ID3D12Resource* image, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        if (before == after) return;
        barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[count++].Transition = {image, 0, before, after};
    };
    change(whole, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    change(part, kEyeInputState, D3D12_RESOURCE_STATE_COPY_DEST);
    list->ResourceBarrier(count, barriers.data());
    const D3D12_TEXTURE_COPY_LOCATION from{whole, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{part, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    const D3D12_BOX box{place.left, place.top, 0, place.left + place.width, place.top + place.height, 1};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    for (UINT i = 0; i < count; ++i) std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
    list->ResourceBarrier(count, barriers.data());
}

bool KeepMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const std::array<MiddleOutput, 2>& eyes,
                PairMiddle& kept, std::vector<ComPtr<ID3D12Resource>>& replaced, std::string& why) {
    constexpr UINT kAround = 3;  // pixels more on each side: the filter that enlarges reads two
    kept.width = 0;
    kept.has = {};
    const auto refuse = [&](const char* reason) { why = reason; return false; };
    std::array<D3D12_BOX, 2> parts;
    UINT plain_width = 0, plain_height = 0;
    const auto full = eyes[0].dense ? eyes[0].dense->GetDesc() : D3D12_RESOURCE_DESC{};
    const auto width = static_cast<UINT>(full.Width), height = full.Height;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& at = eyes[i];
        const auto size = at.dense ? at.dense->GetDesc() : D3D12_RESOURCE_DESC{};
        if (!width || size.Width != width || size.Height != height || !at.eye.width || !at.eye.height ||
            at.drawn.left < at.eye.left || at.drawn.top < at.eye.top) return refuse("no middle of both eyes");
        const float across = static_cast<float>(at.shown_width) / static_cast<float>(at.eye.width),
                    down = static_cast<float>(at.shown_height) / static_cast<float>(at.eye.height);
        const float left = static_cast<float>(at.drawn.left - at.eye.left) * across, top = static_cast<float>(at.drawn.top - at.eye.top) * down;
        const float wide = static_cast<float>(at.drawn.width) * across, high = static_cast<float>(at.drawn.height) * down;
        const UINT x = static_cast<UINT>(std::max(0.f, std::floor(left) - kAround)), y = static_cast<UINT>(std::max(0.f, std::floor(top) - kAround));
        const UINT right = std::min(at.shown_width, static_cast<UINT>(std::ceil(left + wide)) + kAround),
                   bottom = std::min(at.shown_height, static_cast<UINT>(std::ceil(top + high)) + kAround);
        parts[i] = {at.shown_left + x, y, 0, at.shown_left + right, bottom, 1};
        plain_width = std::max(plain_width, right - x), plain_height = std::max(plain_height, bottom - y);
        kept.inside[i] = {left - static_cast<float>(x), top - static_cast<float>(y), wide, high};
        kept.place[i] = {left / static_cast<float>(at.shown_width), top / static_cast<float>(at.shown_height),
                         wide / static_cast<float>(at.shown_width), high / static_cast<float>(at.shown_height)};
    }
    ComPtr<ID3D12Device> device;
    if (FAILED(picture->GetDevice(IID_PPV_ARGS(&device)))) return refuse("device unavailable");
    const auto format = picture->GetDesc().Format;
    // `spare`: how much larger than needed a texture may be. The game's blocks move the edges of the middle a little with each size it draws.
    const auto fit = [&](ComPtr<ID3D12Resource>& texture, UINT wide, UINT high, UINT spare) {
        if (texture) {
            const auto had = texture->GetDesc();
            if (had.Width >= wide && had.Width <= wide + 2 * spare && had.Height >= high && had.Height <= high + spare && had.Format == format) return true;
            replaced.push_back(std::move(texture));
        }
        wide += spare, high += spare / 2;
        const D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, wide, high, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
        return SUCCEEDED(device->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)));
    };
    constexpr UINT kSpare = 32;
    if (!fit(kept.dense, 2 * width, height, 0) || !fit(kept.plain, 2 * plain_width, plain_height, kSpare)) return refuse("no room for the middle of a pair");
    const auto room = kept.plain->GetDesc();
    plain_width = static_cast<UINT>(room.Width / 2), plain_height = room.Height;

    std::array<D3D12_RESOURCE_BARRIER, 3> barriers{};
    UINT count = 0;
    const auto change = [&](ID3D12Resource* image, D3D12_RESOURCE_STATES from) {
        if (from == D3D12_RESOURCE_STATE_COPY_SOURCE) return;
        barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[count++].Transition = {image, 0, from, D3D12_RESOURCE_STATE_COPY_SOURCE};
    };
    change(picture, state);
    for (const auto& eye : eyes) change(eye.dense, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(count, barriers.data());
    const auto image = [](ID3D12Resource* texture) { return D3D12_TEXTURE_COPY_LOCATION{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}; };
    const auto dense = image(kept.dense.Get()), plain = image(kept.plain.Get()), whole = image(picture);
    for (UINT i = 0; i < 2; ++i) {
        const auto from = image(eyes[i].dense);
        list->CopyTextureRegion(&dense, i * width, 0, 0, &from, nullptr);
        list->CopyTextureRegion(&plain, i * plain_width, 0, 0, &whole, &parts[i]);
    }
    for (UINT i = 0; i < count; ++i) std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
    list->ResourceBarrier(count, barriers.data());
    kept.width = width, kept.height = height, kept.plain_width = plain_width, kept.plain_height = plain_height;
    return true;
}

}  // namespace render
