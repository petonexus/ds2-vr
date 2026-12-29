#include "scene.h"

#include <d3dcompiler.h>

#include "xr/convert.h"

namespace lab {
namespace {

using Microsoft::WRL::ComPtr;

constexpr float kNear = 0.05f;
constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;

// A cube of side 1 made from the vertex number. Each side is a little darker than the next, so shapes read as solid.
constexpr char kShader[] = R"(
cbuffer Box : register(b0) { row_major float4x4 clip_from_box; float4 color; };
struct Corner { float4 position : SV_Position; float3 color : COLOR; };
Corner DrawBox(uint id : SV_VertexID) {
    static const float2 square[6] = { {-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1} };
    uint side = id / 6;
    float2 p = square[id % 6] * 0.5;
    float out_ = (side % 2 == 0) ? 0.5 : -0.5;
    float3 at = side < 2 ? float3(p, out_) : side < 4 ? float3(out_, p) : float3(p.x, out_, p.y);
    Corner corner;
    corner.position = mul(clip_from_box, float4(at, 1));
    corner.color = color.rgb * (1 - 0.1 * (side / 2));
    return corner;
}
float4 Fill(Corner corner) : SV_Target { return float4(corner.color, 1); }
)";

struct Constants {
    core::Mat4 clip_from_box;
    float color[4];
};

ComPtr<ID3DBlob> Compile(const char* entry, const char* target, std::string& error) {
    ComPtr<ID3DBlob> code, messages;
    if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, "scene", nullptr, nullptr, entry, target, D3DCOMPILE_ENABLE_STRICTNESS,
                          0, &code, &messages))) {
        error = messages ? static_cast<const char*>(messages->GetBufferPointer()) : "the shader does not compile";
    }
    return code;
}

}  // namespace

core::Frustum FrustumOf(const XrFovf& fov) {
    return core::FrustumFromAngles(fov.angleLeft, fov.angleRight, fov.angleDown, fov.angleUp);
}

std::unique_ptr<Scene> Scene::Create(ID3D12Device* device, const xr::SessionPlan& plan, std::string& error) {
    std::unique_ptr<Scene> scene(new Scene);
    scene->device_ = device;
    scene->format_ = static_cast<DXGI_FORMAT>(plan.color_format);
    scene->width_ = plan.eye_width;
    scene->height_ = plan.eye_height;

    D3D12_ROOT_PARAMETER constants{};
    constants.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    constants.Constants.Num32BitValues = sizeof(Constants) / 4;
    D3D12_ROOT_SIGNATURE_DESC root{1, &constants, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob;
    const ComPtr<ID3DBlob> vertex = Compile("DrawBox", "vs_5_0", error), pixel = Compile("Fill", "ps_5_0", error);
    if (!vertex || !pixel) return nullptr;
    error = "the graphics card cannot draw the scene";
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                           IID_PPV_ARGS(&scene->root_)))) {
        return nullptr;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = scene->root_.Get();
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.DepthStencilState.DepthEnable = TRUE;
    pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;  // 1 is near, 0 is far
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = scene->format_;
    pipeline.DSVFormat = kDepthFormat;
    pipeline.SampleDesc.Count = 1;

    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC depth{};
    depth.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth.Width = scene->width_;
    depth.Height = scene->height_;
    depth.DepthOrArraySize = depth.MipLevels = 1;
    depth.Format = kDepthFormat;
    depth.SampleDesc.Count = 1;
    depth.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    const D3D12_CLEAR_VALUE clear{kDepthFormat, {}};
    const D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    const D3D12_DESCRIPTOR_HEAP_DESC depths{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    if (FAILED(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&scene->pipeline_))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                                               &clear, IID_PPV_ARGS(&scene->depth_))) ||
        FAILED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&scene->targets_))) ||
        FAILED(device->CreateDescriptorHeap(&depths, IID_PPV_ARGS(&scene->depth_views_)))) {
        return nullptr;
    }
    device->CreateDepthStencilView(scene->depth_.Get(), nullptr, scene->depth_views_->GetCPUDescriptorHandleForHeapStart());
    error.clear();
    return scene;
}

void Scene::Draw(ID3D12GraphicsCommandList* list, const xr::StereoFrame& frame, const std::vector<Box>& boxes) {
    Draw(list, frame, boxes, xr::ToEyes(frame.views));
}

void Scene::Draw(ID3D12GraphicsCommandList* list, const xr::StereoFrame& frame, const std::vector<Box>& boxes,
                 const core::EyePair& world_eyes) {
    list->SetGraphicsRootSignature(root_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width_), static_cast<float>(height_), 0, 1};
    const D3D12_RECT whole{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &whole);

    const D3D12_CPU_DESCRIPTOR_HANDLE depth = depth_views_->GetCPUDescriptorHandleForHeapStart();
    for (UINT eye = 0; eye < 2; ++eye) {
        D3D12_CPU_DESCRIPTOR_HANDLE target = targets_->GetCPUDescriptorHandleForHeapStart();
        target.ptr += static_cast<SIZE_T>(eye) * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        D3D12_RENDER_TARGET_VIEW_DESC view{};
        view.Format = format_;
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.FirstArraySlice = eye;
        view.Texture2DArray.ArraySize = 1;
        device_->CreateRenderTargetView(frame.image, &view, target);
        const float background[4]{0.02f, 0.02f, 0.02f, 1};
        list->OMSetRenderTargets(1, &target, FALSE, &depth);
        list->ClearRenderTargetView(target, background, 0, nullptr);
        list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);

        const core::Mat4 clip_from_world = core::Project(FrustumOf(frame.views[eye].fov), kNear) *
                                           core::ViewFrom(eye == 0 ? world_eyes.left : world_eyes.right);
        for (const Box& box : boxes) {
            const Constants constants{clip_from_world * core::Place(box.pose, box.size), {box.red, box.green, box.blue, 1}};
            list->SetGraphicsRoot32BitConstants(0, sizeof(constants) / 4, &constants, 0);
            list->DrawInstanced(36, 1, 0, 0);
        }
    }
}

}  // namespace lab
