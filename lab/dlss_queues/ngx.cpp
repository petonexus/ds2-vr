#include "ngx.h"

#include <nvsdk_ngx_helpers.h>

#include <format>
#include <stdexcept>

namespace queues {
namespace {

// The bench's own number, made up once: NVIDIA asks every program for one.
constexpr char kProject[] = "5b0d6a53-61a2-4c55-9d0e-4f1c7a2e8d34";

void Ngx(NVSDK_NGX_Result result, const char* what) {
    if (NVSDK_NGX_FAILED(result)) throw std::runtime_error(std::format("failed: {} (NGX {:08x})", what, static_cast<unsigned>(result)));
}

class DlssEye final : public Feature {
public:
    DlssEye(ID3D12GraphicsCommandList* list, const Sizes& sizes) : sizes_(sizes) {
        Ngx(NVSDK_NGX_D3D12_AllocateParameters(&parameters_), "room for DLSS's settings");
        // Preset K for every ratio, as in the mod: one left out would fall back to whatever the file takes for it.
        for (const char* ratio : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality,
                                  NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                                  NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance})
            parameters_->Set(ratio, static_cast<unsigned>(NVSDK_NGX_DLSS_Hint_Render_Preset_K));
        parameters_->Set(NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
        NVSDK_NGX_DLSS_Create_Params create{};
        create.Feature = {sizes.in_width, sizes.in_height, sizes.out_width, sizes.out_height, NVSDK_NGX_PerfQuality_Value_MaxQuality};
        create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted | NVSDK_NGX_DLSS_Feature_Flags_IsHDR;
        const auto made = NGX_D3D12_CREATE_DLSS_EXT(list, 1, 1, &handle_, parameters_, &create);
        if (NVSDK_NGX_FAILED(made)) NVSDK_NGX_D3D12_DestroyParameters(parameters_);
        Ngx(made, list->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE ? "DLSS on a compute list" : "DLSS on a drawing list");
    }
    ~DlssEye() override {
        NVSDK_NGX_D3D12_ReleaseFeature(handle_);
        NVSDK_NGX_D3D12_DestroyParameters(parameters_);
    }
    DlssEye(const DlssEye&) = delete;
    DlssEye& operator=(const DlssEye&) = delete;

    void Run(ID3D12GraphicsCommandList* list, const Inputs& inputs, ID3D12Resource* out) override {
        NVSDK_NGX_D3D12_DLSS_Eval_Params eval{};
        eval.Feature.pInColor = inputs.colour;
        eval.Feature.pInOutput = out;
        eval.pInDepth = inputs.depth;
        eval.pInMotionVectors = inputs.motion;
        eval.InJitterOffsetX = inputs.jitter[0];
        eval.InJitterOffsetY = inputs.jitter[1];
        eval.InRenderSubrectDimensions = {sizes_.in_width, sizes_.in_height};
        eval.InReset = inputs.reset;
        Ngx(NGX_D3D12_EVALUATE_DLSS_EXT(list, handle_, parameters_, &eval), "a frame of DLSS");
    }

private:
    const Sizes sizes_;
    NVSDK_NGX_Parameter* parameters_ = nullptr;
    NVSDK_NGX_Handle* handle_ = nullptr;
};

class Dlss final : public Upscaler {
public:
    Dlss(ID3D12Device* device, const std::filesystem::path& dlss, const std::filesystem::path& notes) : device_(device) {
        const std::wstring folder = dlss.wstring();
        const wchar_t* folders[]{folder.c_str()};
        NVSDK_NGX_FeatureCommonInfo info{};
        info.PathListInfo = {folders, 1};
        Ngx(NVSDK_NGX_D3D12_Init_with_ProjectID(kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1", notes.c_str(), device, &info), "NGX starts");
        NVSDK_NGX_Parameter* can = nullptr;
        int available = 0;
        const bool told = NVSDK_NGX_SUCCEED(NVSDK_NGX_D3D12_GetCapabilityParameters(&can));
        if (told) {
            can->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
            NVSDK_NGX_D3D12_DestroyParameters(can);
        }
        if (!available) {
            NVSDK_NGX_D3D12_Shutdown1(device);
            throw std::runtime_error("failed: this card and driver offer DLSS");
        }
    }
    ~Dlss() override { NVSDK_NGX_D3D12_Shutdown1(device_); }
    Dlss(const Dlss&) = delete;
    Dlss& operator=(const Dlss&) = delete;

    std::unique_ptr<Feature> Make(ID3D12GraphicsCommandList* list, const Sizes& sizes) override { return std::make_unique<DlssEye>(list, sizes); }

private:
    ID3D12Device* device_;
};

}  // namespace

std::unique_ptr<Upscaler> StartDlss(ID3D12Device* device, const std::filesystem::path& dlss, const std::filesystem::path& notes) {
    return std::make_unique<Dlss>(device, dlss, notes);
}

}  // namespace queues
