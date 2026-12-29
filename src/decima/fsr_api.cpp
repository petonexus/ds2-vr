#include "decima/fsr_api.h"

#include <windows.h>
#include <d3d12.h>

#include <bit>
#include <cmath>
#include <utility>

#include "decima/memory.h"

namespace decima::fsr {
namespace {

// The texture branch of 0xD317B0 and the three states of 0xD36D60 used here. Decline anything else.
std::uint32_t TextureFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return 4;
        case DXGI_FORMAT_R11G11B10_FLOAT: return 16;
        case DXGI_FORMAT_R16G16_FLOAT: return 18;
        case DXGI_FORMAT_R32_FLOAT: return 28;
        case DXGI_FORMAT_R8_UNORM: return 25;
        default: return 0;
    }
}

bool Convert(dlss::Picture picture, Surface& target) noexcept {
    if (!picture.resource) return false;
    const auto desc = static_cast<ID3D12Resource*>(picture.resource)->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.MipLevels != 1 || desc.DepthOrArraySize != 1 ||
        desc.SampleDesc.Count != 1 || desc.Width > 8192 || desc.Height > 4096) return false;
    const auto format = TextureFormat(desc.Format);
    const auto state = picture.state == 0x40 ? 4u : picture.state == 0xC0 ? 12u : picture.state == 8 ? 2u : 0u;
    if (!format || !state) return false;
    const bool writable = (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) != 0;
    target = {picture.resource, 2, format, static_cast<std::uint32_t>(desc.Width), desc.Height, 1, 1, 0,
              writable ? 2u : 0u, state, 0};
    return true;
}

}  // namespace

Api LoadedApi() noexcept {
    const auto module = GetModuleHandleW(L"amd_fidelityfx_loader_dx12.dll");
    if (!module) return {};
    return {std::bit_cast<Api::Create*>(GetProcAddress(module, "ffxCreateContext")),
            std::bit_cast<Api::Destroy*>(GetProcAddress(module, "ffxDestroyContext")),
            std::bit_cast<Api::Submit*>(GetProcAddress(module, "ffxDispatch"))};
}

const void* Allocator(const void* upscaler) noexcept {
    if (!Available(upscaler)) return nullptr;
    const auto address = reinterpret_cast<std::uintptr_t>(upscaler) + 0x68;
    std::array<void*, 3> callbacks{};
    return ReadMemory(address, callbacks) && callbacks[1] && callbacks[2] ? reinterpret_cast<const void*>(address) : nullptr;
}

std::optional<CreateInfo> Settings(const Inputs& inputs, const Eye& eye, const Backend& backend) noexcept {
    const auto& f = inputs.flags;
    for (const auto value : f) if (value > 1) return {};
    if (!backend.device || !f[1] || !f[2] || f[7]) return {};
    const auto flags = (f[6] ? 0x20u : 0u) | 8u | (f[3] ? 16u : 0u) | 4u |
                       (f[5] ? 0x100u : 0u) | (f[4] ? 0u : 1u);
    return CreateInfo{0x10000, &backend, flags, eye.tile.drawn, eye.tile.shown};
}

std::optional<SubmitInfo> Describe(const Inputs& inputs, const Eye& eye, bool reset, void* commands, const Pictures& pictures) noexcept {
    SubmitInfo out{};
    out.commands = commands;
    if (!commands || !Convert(pictures.colour, out.colour) || !Convert(pictures.depth, out.depth) ||
        !Convert(pictures.motion, out.motion) || !Convert(pictures.output, out.output) ||
        (!inputs.flags[6] && !Convert(pictures.exposure, out.exposure)) ||
        (pictures.reactive.resource && !Convert(pictures.reactive, out.reactive)) ||
        (pictures.composition.resource && !Convert(pictures.composition, out.composition))) return {};
    out.jitter = eye.jitter_pixels;
    out.scale = eye.motion_pixels;
    out.drawn = eye.tile.drawn;
    out.shown = eye.tile.shown;
    out.sharpness = inputs.sharpness;
    out.sharpen = out.sharpness > 0;
    out.milliseconds = inputs.seconds * 1000;
    out.exposure_scale = 1;
    out.reset = reset;
    out.near_value = inputs.planes[0];
    out.far_value = inputs.planes[1];
    out.fov = inputs.fov;
    out.metres = inputs.metres;
    if (!(out.milliseconds > 0 && std::isfinite(out.milliseconds) && out.fov > 0 && out.fov < 3.15f &&
          out.metres > 0 && std::isfinite(out.metres) && out.sharpness >= 0 && out.sharpness <= 1 &&
          std::isfinite(out.near_value) && std::isfinite(out.far_value))) return {};
    return out;
}

bool Contexts::Open(std::size_t side, const Api& api, const void* allocator, const CreateInfo& settings) noexcept {
    if (side >= 2 || handles_[side] || !api.create || !api.submit || !api.destroy || !allocator ||
        !settings.backend || !settings.backend->device || (side == 1 && (!handles_[0] || allocator != allocator_))) return false;
    if (!side) {
        if (handles_[1]) return false;
        allocator_ = allocator;
        api_ = api;
    }
    void* made = nullptr;
    if (api_.create(&made, &settings, allocator_) != 0 || !made || made == handles_[1 - side]) return false;
    handles_[side] = made;
    return true;
}

std::uint32_t Contexts::Submit(std::size_t side, const SubmitInfo& info) noexcept {
    if (side >= 2 || !ready()) return UINT32_MAX;
    return api_.submit(&handles_[side], &info);
}

bool Contexts::Close() noexcept {
    bool ok = true;
    for (auto& handle : handles_) {
        if (handle && api_.destroy(&handle, allocator_) != 0) ok = false;
        handle = nullptr;
    }
    return ok;
}

}  // namespace decima::fsr
