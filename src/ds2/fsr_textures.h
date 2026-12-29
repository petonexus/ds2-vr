// Temporary inputs are reused in command-list order. Each eye keeps its own output until both calls succeed.
#pragma once

#include "decima/fsr_api.h"
#include "render/eye_output.h"
#include "render/middle_pictures.h"

namespace ds2::fsr {

struct Textures {
    using Arguments = decima::dlss::Arguments;
    using Picture = decima::dlss::Picture;

    render::EyePlace right{}, destination{};
    render::EyeSource colour{}, depth{}, motion{}, reactive{};
    ID3D12Resource* atlas = nullptr;
    std::array<ID3D12Resource*, 2> outputs{};

    bool Prepare(const Arguments& args, const decima::fsr::Inputs& input, const decima::fsr::Dispatch& work, std::string& why) {
        // The simulator's measured path: full native targets, one R8 mask and a single exposure shared by the atlas.
        const auto surface = [](Picture value, DXGI_FORMAT format, decima::dlss::Size size, UINT state) {
            if (!value.resource || value.state != state) return false;
            const auto d = static_cast<ID3D12Resource*>(value.resource)->GetDesc();
            return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize == 1 && d.MipLevels == 1 &&
                   d.Width == static_cast<UINT>(size.width) && d.Height == static_cast<UINT>(size.height) &&
                   d.SampleDesc.Count == 1 && d.Format == format;
        };
        const auto size = args.shown();
        constexpr UINT read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (!surface(args.colour(), DXGI_FORMAT_R11G11B10_FLOAT, size, read) ||
            !surface(args.output(), DXGI_FORMAT_R11G11B10_FLOAT, size, D3D12_RESOURCE_STATE_UNORDERED_ACCESS) ||
            !surface(args.motion(), DXGI_FORMAT_R16G16_FLOAT, size, read) ||
            !surface(args.depth(), DXGI_FORMAT_R32G8X24_TYPELESS, size, read) ||
            !surface(args.hint(), DXGI_FORMAT_R8_UNORM, size, read) || !surface(input.exposure, DXGI_FORMAT_R8_UNORM, {1, 1}, read) ||
            input.composition.resource || args.colour().resource == args.output().resource) {
            why = "unrecognised source surfaces";
            return false;
        }
        const auto place = [](decima::dlss::Size tile) {
            return render::EyePlace{static_cast<UINT>(tile.width), static_cast<UINT>(tile.width), static_cast<UINT>(tile.height)};
        };
        right = place(work.right.tile.drawn);
        destination = place(work.right.tile.shown);
        const auto source = [&](Picture value) {
            auto* texture = static_cast<ID3D12Resource*>(value.resource);
            return render::EyeSource{render::EyeInput(texture, right, why), texture, static_cast<D3D12_RESOURCE_STATES>(value.state)};
        };
        colour = source(args.colour());
        depth = source(args.depth());
        motion = source(args.motion());
        reactive = source(args.hint());
        if (!colour.eye || !depth.eye || !motion.eye || !reactive.eye) return false;
        atlas = static_cast<ID3D12Resource*>(args.output().resource);
        for (unsigned side = 0; side < 2; ++side) {
            outputs[side] = render::LargerEye(atlas, side, destination.width, destination.height, why);
            if (!outputs[side]) return false;
        }
        return outputs[0] != outputs[1];
    }

    decima::fsr::Pictures For(std::size_t side, ID3D12Resource* sky, Picture exposure) const {
        const auto local = [](void* texture) { return Picture{texture, render::kEyeInputState}; };
        return {local(colour.eye), local(depth.eye), local(side || !sky ? motion.eye : sky), exposure,
                local(reactive.eye), {}, {outputs[side], D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    }

    void Read(ID3D12GraphicsCommandList* list, std::size_t side, bool has_sky) const {
        auto where = right;
        if (!side) where.left = 0;
        render::TakeFromPlace(list, where, colour, depth);
        if (has_sky) render::TakeFromPlace(list, where, reactive);
        else render::TakeFromPlace(list, where, motion, reactive);
    }

    void Publish(ID3D12GraphicsCommandList* list) const {
        render::PutInPlace(list, outputs[0], atlas, {0, destination.width, destination.height});
        render::PutInPlace(list, outputs[1], atlas, destination);
    }
};

}  // namespace ds2::fsr
