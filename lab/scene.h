// A stand-in for the game: flat colours in a Direct3D 12 scene whose every distance is known.
#pragma once

#include <wrl/client.h>

#include <memory>
#include <string>
#include <vector>

#include "core/eyes.h"
#include "core/projection.h"
#include "xr/session.h"

namespace lab {

struct Box {
    core::Pose pose;
    core::Vec3 size;  // metres
    float red = 0, green = 0, blue = 0;
};

// The part of the view an OpenXR eye covers.
core::Frustum FrustumOf(const XrFovf& fov);

class Scene {
public:
    // Null, with the reason in `error`, when the device cannot draw it.
    static std::unique_ptr<Scene> Create(ID3D12Device* device, const xr::SessionPlan& plan, std::string& error);

    // Draws `boxes` for both eyes into the frame's picture, which stays a render target.
    void Draw(ID3D12GraphicsCommandList* list, const xr::StereoFrame& frame, const std::vector<Box>& boxes);

    // Render from world-space eye poses while keeping the runtime's FOV for each eye.
    void Draw(ID3D12GraphicsCommandList* list, const xr::StereoFrame& frame, const std::vector<Box>& boxes,
              const core::EyePair& world_eyes);

private:
    Scene() = default;

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> targets_, depth_views_;
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    UINT width_ = 0, height_ = 0;
};

}  // namespace lab
