// Draws what Dear ImGui laid out onto an image of the headset's overlay (the panel).
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct ImDrawData;
struct ImGuiContext;
struct ImGui_ImplDX12_InitInfo;

namespace render {

// The image comes out see-through where nothing was drawn, with premultiplied alpha, and the colours ImGui was given are
// the colours that show, whatever the image's format. An sRGB image holds light, as the headset's compositor reads it, so
// ImGui's colour codes go in as light and the layers blend in light. ImGui's vertices hold 8 bits, so the darkest greys
// lose some of their steps: below 64 of 255 a code can come out up to 6 off, from 64 up it is at most 1.
class PanelPicture {
public:
    // `format` is the overlay swapchain's, the session plan's colour format: 8 bits in four channels, RGBA or BGRA, sRGB or
    // not. `queue` is the one the lists go to: ImGui's renderer sends the font atlas through it. `context` is the ImGui
    // context the layout runs in (PanelUi's); the picture's renderer joins it, so create it before the layout's first frame.
    // A context has one renderer at a time. Null, with the reason in `error`, when any of that is not so.
    //
    // The layout (an ImGui frame), Record, Warm and the destructor all run on one thread: ImGui's current context is global.
    static std::unique_ptr<PanelPicture> Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format,
                                                ImGuiContext* context, std::string& error);
    // Take it down in this order: wait for the GPU, destroy the picture, destroy the context.
    ~PanelPicture();
    PanelPicture(const PanelPicture&) = delete;
    PanelPicture& operator=(const PanelPicture&) = delete;

    // Does now the texture work that `draw` has pending: makes, fills and drops the textures of the font atlas, which Record
    // would otherwise do while it records. No list, no image. Call it where waiting is harmless, once for each layout the
    // panel can show: it sends the upload through the queue and waits for the GPU to get that far, which behind a game's
    // work can take as long as that work does. False with the reason when `draw` is none.
    bool Warm(ImDrawData* draw, std::string& error);

    // Records into `list`: clear `image` to transparent, then draw `draw`. `image` arrives as a render target and is left as
    // one. It must be the size of the layout (`draw`'s display size times its framebuffer scale). At most six lists that
    // hold a picture may be waiting on the GPU when the next is recorded: that is how many GpuWork lets there be.
    //
    // For a layout that was warmed, and has since only drawn what it drew then, this never waits for the GPU. A glyph or a
    // size that was never warmed is uploaded while this records, and this waits for the GPU to reach the upload. False with
    // the reason; nothing is recorded then that would leave the list unusable. `draw` is as it was before.
    bool Record(ID3D12GraphicsCommandList* list, ImDrawData* draw, ID3D12Resource* image, std::string& error);

private:
    PanelPicture() = default;
    // The renderer's calls for the descriptors of its textures, one in the heap each.
    static void Allocate(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu);
    static void Free(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE gpu);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;  // the renderer holds it without a reference
    ImGuiContext* context_ = nullptr;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    bool encoded_ = false;  // an sRGB image: the colours go in as light
    bool joined_ = false;   // the renderer is started in the context
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> textures_;  // for the shaders: the font atlas, and the one it grows into
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> target_;    // one view, made again for each image
    std::vector<UINT> free_;                                  // the places in `textures_` that nothing uses
    UINT step_ = 0;
    std::array<std::uint8_t, 256> light_{};                   // the light of each colour code, in 8 bits
    std::vector<std::uint32_t> colours_;                      // the colours the vertices had, while they hold light
};

}  // namespace render
