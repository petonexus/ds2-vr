// The clouds of the left eye. The game traces them once for the right eye's wide record, and ColorizePass reads the left half of
// that picture for the left eye. This moves the band that holds the left eye's own directions there for the length of its pass.
#pragma once

#include <cstdint>
#include <optional>
#include <wrl/client.h>

#include <d3d12.h>

#include "core/live.h"
#include "render/picture_band.h"

namespace ds2 {

// The right eye's call comes first and says how far its record reaches. Call it for every ColorizePass while a pair is drawn.
void NoteWideEye(const void* view_context, std::optional<std::uint32_t> frame);
// While no pair is drawn: a right eye noted before a pair stopped is not this frame's.
void ForgetWideEye();

// Lives for the left eye's call of ColorizePass, while a pair is drawn. Moves the band at once, if anything is as it was
// seen, and puts back all borrowed edges when it ends. The optional high clouds must pass an initial state check.
class LeftEyeClouds {
public:
    LeftEyeClouds(const live::Host& host, const void* gpu, const void* view_context, const void* target, const void* first,
                  const void* second, std::optional<std::uint32_t> frame);
    ~LeftEyeClouds();
    LeftEyeClouds(const LeftEyeClouds&) = delete;
    LeftEyeClouds& operator=(const LeftEyeClouds&) = delete;

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> observe_;
    const void* context_ = nullptr;
    const live::Host* reporter_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    render::BandLayers moved_;
    std::size_t layers_ = 2;
    auto Layers() const { return std::span(moved_).first(layers_); }
    render::Band moved_band_{};
};

}  // namespace ds2
