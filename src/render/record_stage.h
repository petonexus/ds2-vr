// The left eye of the headset's finished pictures, copied to a graphics device of the recording's own and drawn there again.
// Nothing here waits for the game's card work, and the game's device only ever sees one copy a picture.
#pragma once

#include <d3d11_4.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "core/steady_look.h"

namespace render {

struct RecordPicture {
    float flat = 0;         // the shape, width by height, of a flat picture that fills the eye's image; 0 for an eye
    core::DrawnLook drawn;  // how the eye was drawn
    core::Frustum eye;      // its field without what a turn adds: the lens of the recording is made from it
};

class RecordStage {
public:
    // Null, with the reason in `error`, when the card or the format does not allow it. `width` and `height` are those of one eye.
    static std::unique_ptr<RecordStage> Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, UINT width,
                                               UINT height, std::string& error);
    RecordStage(const RecordStage&) = delete;
    RecordStage& operator=(const RecordStage&) = delete;

    // On the thread that draws the eyes. Copies slice zero of the headset's image, which comes and goes as a render target. False,
    // with nothing recorded, while the recording still reads every place.
    bool Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* eyes, const RecordPicture& picture);
    // After Copy said yes, once the list was submitted to the queue, or was not.
    void Submitted(bool ran);

    // The rest is for the recording's own thread. The newest picture that the card has finished, null before the first.
    const RecordPicture* Newest();
    // What Newest gave last, onto a target of `width` by `height` at this corner of a texture.
    bool Draw(ID3D11Texture2D* texture, POINT corner, UINT width, UINT height, const core::PictureMap& map);
    bool lost() const { return lost_; }  // the card is gone
    void WaitForCopies();  // until no copy is on its way; Copy must not be called any more
    ID3D11Device* device() const { return device_.Get(); }
    ID3D11DeviceContext* context() const { return context_.Get(); }

private:
    enum class Use { Free, Filling, Ready, Shown, Leaving };
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D12Resource> written;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> read;
        Microsoft::WRL::ComPtr<ID3D11Query> left;  // passed once the last draw that read it is done
        RecordPicture picture;
        UINT64 copy = 0;
        std::atomic<Use> use = Use::Free;
    };
    RecordStage() = default;
    bool OpenDevice(ID3D12Device* device, std::string& error);
    bool OpenSlots(ID3D12Device* device, DXGI_FORMAT format, std::string& error);

    // One shown, one that its last draw still reads, one that the card is copying and one to write.
    std::array<Slot, 4> slots_;
    Slot* filling_ = nullptr;  // on the eyes' thread
    Slot* shown_ = nullptr;    // on the recording's
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> copied_;
    std::atomic<UINT64> copies_ = 0;
    UINT width_ = 0, height_ = 0;
    bool lost_ = false;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> corners_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> show_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
};

}  // namespace render
