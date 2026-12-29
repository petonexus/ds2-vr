// Images for the headset that hold more pixels than the game's picture, with the middle of each eye as fine as a second DLSS made it.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "render/middle_pictures.h"
#include "xr/border_need.h"

namespace render {

// What the dense middles add to the eyes, in stops. Left eye first.
struct MiddleDetail {
    std::array<ID3D12Resource*, 2> eyes{};  // in PIXEL_SHADER_RESOURCE | NON_PIXEL_SHADER_RESOURCE, or in COMMON (DenseEyes::Beside)
    UINT width = 0, height = 0;
    std::array<std::array<float, 4>, 2> place{};  // PairMiddle::place
    float unit = 1;                               // how many stops 1 stands for
};

// The part of each eye's picture that the headset's image shows, as shares of it: left, top, width, height. Left eye first.
using EyeWindows = std::array<std::array<float, 4>, 2>;
inline constexpr EyeWindows kAllOfIt{{{0, 0, 1, 1}, {0, 0, 1, 1}}};
// The window, moved to the `place` of the detail wherever the two end less than a pixel of the image apart, each way by itself. Read between
// two pixels, a row loses the finest third of what it has.
std::array<float, 4> Aligned(const std::array<float, 4>& window, const std::array<float, 4>& place, float width, float height);
// The place of a middle of `size` pixels, moved by a third of a pixel at most so that it stands on whole pixels of the `image`, where it has very
// nearly as many of them as the image has there. `border`: pixels of the image before the eye's picture begins. Else nothing,
// and so for one that fills most of the image: the larger eyes of the other forms (ds2/picture_form.h) stay as they were.
std::optional<std::array<float, 4>> OnWholePixels(const std::array<float, 4>& place, const std::array<float, 2>& size, const std::array<float, 2>& image, const std::array<float, 2>& border);
// Whether each of its pixels is one of the image already, as those of a middle that was moved so and of the larger eyes are: nothing is read between two.
bool PixelForPixel(const std::array<float, 4>& place, const std::array<float, 2>& size, const std::array<float, 2>& image, const std::array<float, 2>& border);

class DenseEyes {
public:
    // How many pixels of the image stand for one of the picture, each way.
    static constexpr float kDensity = 1.5f;

    // `width` and `height` with the border: how large inner() is. `border_x` and `border_y`: where the eye's picture begins in it.
    static std::unique_ptr<DenseEyes> Create(ID3D12Device* device, DXGI_FORMAT target, UINT width, UINT height, UINT border_x, UINT border_y,
                                             std::string& error);

    // Whether the lists that Of gets are of a compute queue. What it and Between give is then in COMMON, which either queue may read as it is.
    // The passes for it are made when it is first asked for. False: the card refused one, and all stays as it was, on the drawing queue.
    bool Beside(bool on);

    // Two slices to draw the eyes on as if they were the headset's image. In RENDER_TARGET.
    ID3D12Resource* inner() const { return inner_.Get(); }

    // The detail of one pair, made at its first use, or as PairMiddle::stops has it already. `draw` tells pairs apart, and the one of `other` stays as it is. Null: there is none.
    const MiddleDetail* Of(ID3D12GraphicsCommandList* list, const PairMiddle& pair, std::uint64_t draw, std::uint64_t other);
    // Room for what is made between two such, or null when they differ in size.
    const MiddleDetail* Between(const MiddleDetail& before, const MiddleDetail& newest);

    // Draws inner() on the headset's image, which starts and ends in RENDER_TARGET. `around`: how much of the border anyone sees,
    // past the `window`.
    bool Finish(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const MiddleDetail* detail, const std::array<xr::BorderPart, 2>& around,
                std::string& error, const EyeWindows& window = kAllOfIt);

private:
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    enum Target { Rough, FirstSlot, Slices = FirstSlot + 6, kTargets = Slices + 2 };
    static constexpr UINT kTables = 64, kReads = 3, kTable = kReads + 1;
    struct Constants {
        std::array<float, 4> place;
        float size[2], plain[2], target[2], border[2], picture[2], eye, decode, detail, same, free[2];
        std::array<float, 4> window;
    };
    struct Slot {
        std::array<Com<ID3D12Resource>, 2> textures, before;  // before: of the last other size, which the card may still read
        MiddleDetail detail;
        std::uint64_t draw = 0;
        UINT calm = 0;  // pairs since `before` was put aside
    };
    static constexpr UINT kCalm = 300;  // ten seconds: the card has long finished with it

    DenseEyes() = default;
    // Pixels of the headset's image: of the eye's picture, and before it begins.
    struct OnImage { std::array<float, 2> size, border; };
    OnImage Image() const;
    // Where a middle of `width` x `height` pixels stands on whole pixels of that image, if it is laid so.
    std::optional<std::array<float, 4>> Placed(const std::array<float, 4>& place, UINT width, UINT height, UINT eye) const;
    static void Calm(Slot& slot);
    bool Room(Slot& slot, UINT index, UINT width, UINT height);
    Com<ID3D12Resource> Detail(UINT width, UINT height, D3D12_RESOURCE_STATES rest) const;
    D3D12_GPU_DESCRIPTOR_HANDLE Table(const std::array<ID3D12Resource*, 2>& reads, int slice, ID3D12Resource* write);
    // One pass over `width` x `height`, on a compute queue. `rest`: the state that `write` comes from and goes back to.
    void Run(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, ID3D12Resource* read, ID3D12Resource* other,
             ID3D12Resource* write, D3D12_RESOURCE_STATES rest, UINT width, UINT height);
    D3D12_CPU_DESCRIPTOR_HANDLE TargetAt(UINT index) const;
    void Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, const std::array<ID3D12Resource*, 2>& reads,
              int slice, UINT target, UINT width, UINT height, const D3D12_RECT& part);

    Com<ID3D12Device> device_;
    Com<ID3D12RootSignature> root_;
    Com<ID3D12PipelineState> difference_, quiet_, finish_, difference_beside_, quiet_beside_;
    bool beside_ = false;
    D3D12_RESOURCE_STATES rest_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;  // of what is not being drawn
    Com<ID3D12DescriptorHeap> tables_, targets_;
    Com<ID3D12Resource> inner_, rough_, rough_before_;
    std::array<Slot, 3> slots_;  // two pairs, and what is made between them
    DXGI_FORMAT target_ = DXGI_FORMAT_UNKNOWN, codes_ = DXGI_FORMAT_UNKNOWN;
    bool decode_ = false;
    std::array<double, 2> grown_{kDensity, kDensity};  // pixels of the last image for one of inner(), each way
    UINT width_ = 0, height_ = 0, border_x_ = 0, border_y_ = 0, table_ = 0;
};

}  // namespace render
