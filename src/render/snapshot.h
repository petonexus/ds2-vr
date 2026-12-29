// The mod's own pictures: what was drawn for an eye, before the headset's software touches it.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace render {

class Snapshot {
public:
    // Records a copy of one slice of `texture`, which is in `state` before and after. Null, with the reason in `error`,
    // for a texture it cannot read.
    static std::unique_ptr<Snapshot> Record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
                                            ID3D12Resource* texture, UINT slice, D3D12_RESOURCE_STATES state,
                                            std::string& error);
    // The same in two steps, for a copy inside a frame of the headset: Prepare makes the memory for a part of such a texture, on any
    // thread, and Copy only records the copy. `part` must lie inside.
    struct Part {
        UINT x = 0, y = 0, width = 0, height = 0;
    };
    static std::unique_ptr<Snapshot> Prepare(ID3D12Device* device, const D3D12_RESOURCE_DESC& texture, Part part, std::string& error);
    void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, UINT slice, D3D12_RESOURCE_STATES state) const;
    // Writes the picture as PNG. Call it once the GPU has finished the list, on a thread that has COM.
    // The HUD needs its alpha. Game and headset screenshots are opaque. With `width` and `height` it is drawn at that size.
    bool Save(const std::filesystem::path& file, std::string& error, bool preserve_alpha = false, UINT width = 0, UINT height = 0) const;
    // The same picture at `width` by `height`, opaque, each pixel in the order of bytes that the texture has. Empty when it cannot be read.
    std::vector<std::uint32_t> Small(UINT width, UINT height) const;
    // Retained by the native queue when a timed-out save spans a live DLL change.
    ID3D12Resource* readback() const { return buffer_.Get(); }

private:
    Snapshot() = default;

    Microsoft::WRL::ComPtr<ID3D12Resource> buffer_;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout_{};
    UINT64 bytes_ = 0;
    Part part_{};
};

}  // namespace render
