// A small picture that is ready as bytes and goes onto an image of the headset's overlay as it is.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace render {

class StillPicture {
public:
    // Memory for a picture of this size, four bytes a pixel. Null, with the reason in `error`, when the device has none.
    static std::unique_ptr<StillPicture> Create(ID3D12Device* device, UINT width, UINT height, std::string& error);
    ~StillPicture();
    StillPicture(const StillPicture&) = delete;
    StillPicture& operator=(const StillPicture&) = delete;

    // The bytes in the order of the image that they go to, row by row. False for another number of pixels. The card must be done with
    // the lists that Record wrote before.
    bool Fill(std::span<const std::uint32_t> pixels);
    // `image` has the picture's size and is a render target, before and after. False, with nothing recorded, for any other image.
    bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* image) const;

private:
    StillPicture() = default;
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer_;
    std::byte* bytes_ = nullptr;  // buffer_, mapped for as long as it is there
    UINT width_ = 0, height_ = 0;
};

}  // namespace render
