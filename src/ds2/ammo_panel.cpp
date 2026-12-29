#include "ds2/ammo_panel.h"

#include <windows.h>

#include <atomic>

#include "core/ideas.h"
#include "core/json.h"
#include "core/wrist.h"
#include "ds2/cargo_label.h"
#include "render/gpu_work.h"

namespace ds2 {
namespace {

constexpr float kWidth = .075f;            // metres: a little less than the monitor on the other hand
constexpr float kNear = .15f, kFar = 1.1f;  // from the eyes; past an arm it is not the player's hand
std::atomic<std::uint64_t> g_frames = 0, g_drawn_at = 0;
std::atomic<std::uint64_t> g_count = 0;  // rounds in the high half, reserve in the low, all ones for none
std::atomic<std::uint64_t> g_case_frames = 0, g_case_at = 0;
std::atomic<core::CaseLeft> g_case{};

}  // namespace

bool AmmoPanel::Open(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, std::string& error) {
    picture_.reset();
    ui_ = std::make_unique<render::PanelUi>();
    picture_ = render::PanelPicture::Create(device, queue, format, ui_->context(), error);
    if (!picture_) return false;
    // Every digit in both sizes, so that no count is the first to need an upload.
    for (const auto& count : {core::AmmoCount{1234, 9999, 5678}, core::AmmoCount{5678, 9999, 9012}, core::AmmoCount{90, 9999, 34}}) {
        ui_->WristAmmo(count);
        if (picture_->Warm(ui_->draw_data(), error)) continue;
        picture_.reset();
        return false;
    }
    ui_->WristCase({100});  // the sign of the percent, for its digits are there
    if (!picture_->Warm(ui_->draw_data(), error)) {
        picture_.reset();
        return false;
    }
    ui_->WristCase({0, false, true, true});
    if (!picture_->Warm(ui_->draw_data(), error)) {
        picture_.reset();
        return false;
    }
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {  // and the letters of the sign in the dark
        ui_->SetLanguage(language);
        for (const bool longer : {false, true}) {
            ui_->DarkSign(1, 1, longer);
            if (picture_->Warm(ui_->draw_data(), error)) continue;
            picture_.reset();
            return false;
        }
    }
    return true;
}

void AmmoPanel::Place(xr::Overlay& overlay, render::GpuWork& gpu, const std::optional<core::Pose>& grip,
                      const core::Pose& head, const core::SprayState& spray, std::uint64_t now) {
    overlay.draw = nullptr;
    overlay.shown = {};
    const bool load = spray.held && core::Ideas::On(core::Idea::CaseWrist);
    if (!load || !grip || !picture_) g_case_at = 0;
    if (!picture_ || !grip) {
        count_.reset();
        case_ = {};
        at_ = 0;
        return;
    }
    if (spray.held) {
        at_ = 0;
        count_.reset();
        g_drawn_at = 0;
    } else if (!at_ || now < at_ || now - at_ >= 100) {
        at_ = now;
        count_ = AmmoInHand(now);
    }
    const auto cases = load ? SprayLoadNow(now) : SprayLoad{};
    const bool hand = spray.at == static_cast<int>(core::SprayAt::Case) && cases.left;
    const auto left = case_.WithSpray(now, load, hand || !cases.worst ? cases.left : cases.worst);
    const auto place = load ? core::WristLoad(*grip, head) : core::WristCounter(*grip, true, head);
    const float away = core::Length(head.position - place.position);
    if ((!count_ && !left) || away < kNear || away > kFar) return;
    if (count_) ui_->WristAmmo(*count_);
    else ui_->WristCase(*left);
    const auto& turn = place.orientation;
    overlay.image_width = render::kPanelWidth;
    overlay.image_height = render::kPanelHeight;
    overlay.width = render::kAmmoWidth;
    overlay.height = render::kAmmoHeight;
    overlay.plane = {{{turn.x, turn.y, turn.z, turn.w}, {place.position.x, place.position.y, place.position.z}}, kWidth, kWidth * render::kAmmoHeight / render::kAmmoWidth};
    overlay.pixels = {ui_->picture(), {0, 0, overlay.width, overlay.height}, 1};
    overlay.draw = [this, &gpu](ID3D12Resource* image) {
        std::string error;
        bool recorded = false;
        const bool ran = gpu.TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = picture_->Record(list, ui_->draw_data(), image, error);
        }, error);
        return ran && recorded;
    };
    if (!count_) {
        overlay.shown = [left = *left] {
            ++g_case_frames;
            g_case_at = GetTickCount64();
            g_case = left;
        };
        return;
    }
    overlay.shown = [count = *count_] {
        ++g_frames;
        g_drawn_at = GetTickCount64();
        g_count = std::uint64_t{count.loaded} << 32 | count.reserve.value_or(0xFFFFFFFF);
    };
}

std::string AmmoPanelJson(std::uint64_t now) {
    const auto at = g_drawn_at.load(), count = g_count.load();
    core::Json json;
    json.Add("frames", g_frames.load()).Add("shown", at && (at > now || now - at < 250));
    if (at) {
        json.Add("loaded", static_cast<unsigned>(count >> 32));
        const auto reserve = static_cast<std::uint32_t>(count);
        json.Raw("reserve", reserve == 0xFFFFFFFF ? "null" : std::to_string(reserve));
    }
    return json.Text();
}

std::string WristCaseJson(std::uint64_t now) {
    const auto at = g_case_at.load();
    const auto left = g_case.load();
    core::Json json;
    json.Add("frames", g_case_frames.load()).Add("shown", at && (at > now || now - at < 250));
    if (at) json.Raw("percent", left.unknown ? "null" : std::to_string(left.percent))
        .Add("rises", left.rises).Add("load", left.load).Add("left", true);
    return json.Text();
}

}  // namespace ds2
