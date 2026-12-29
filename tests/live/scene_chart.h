// A scene in the stand-in, with a transparent HUD for the stereo pair and a complete native picture.
// The original game draws the HUD into the native frame. Only its separate HUD can be cropped in VR.
#pragma once

#include <atomic>

#include "../scene_choice_image.h"
#include "core/live.h"
#include "ds2/scene_show.h"
#include "ds2/subtitles.h"
#include "render/gpu_work.h"
#include "render/still_picture.h"

namespace fixture {

class SceneChart {
public:
    enum Page { Off, Blank, Pad, Labels, Hidden, Film, Menu };
    std::atomic<Page> page = Off;

    void Open(const live::Host& host, ds2::SceneWay way) {
        ds2::StartSubtitles(host);
        ds2::SettleScene(way, decima::SceneFront::Live);
        page = Blank;
        started_ = true;
    }
    void Close() {
        if (!started_) return;
        page = Off;
        ds2::StopSubtitles();
        ds2::ForgetScene();
        hud_.Reset(), original_.Reset(), film_.Reset();
        drawn_ = Off;
        started_ = false;
    }

    // The test changes only the separate interface. The original picture has the complete question in both cases.
    bool Present(live::Presented& shown, bool native) {
        const auto wanted = page.load();
        if (wanted == Off) return true;
        if (wanted != drawn_) {
            SceneChoiceImage image(1280, 720);
            if (wanted == Pad) image.Pad();
            if (wanted == Labels) image.Four();
            if (wanted == Film || wanted == Menu) image.Label(image.x, image.y, image.kWhite);
            if (!Upload(shown, image, hud_, false)) return false;
            if (wanted == Film && !film_) {
                std::replace(image.pixels.begin(), image.pixels.end(), 0u, 0xff504438u);
                if (!Upload(shown, image, film_, true)) return false;
            }
            if (!original_) {
                image.Four();
                std::replace(image.pixels.begin(), image.pixels.end(), 0u, 0xff504438u);
                if (!Upload(shown, image, original_, true)) return false;
            }
            drawn_ = wanted;
        }
        // The stereo composite offers the HUD. In native mode the game keeps drawing into that same texture.
        if (!native) ds2::OfferInterface(hud_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (native && wanted == Film) shown.buffer = film_.Get();
        else if (native && (wanted == Pad || wanted == Labels || wanted == Hidden)) shown.buffer = original_.Get();
        return true;
    }

private:
    using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;
    bool started_ = false;
    Page drawn_ = Off;
    Texture hud_, original_, film_;

    static bool Upload(const live::Presented& shown, const SceneChoiceImage& image, Texture& texture, bool native) {
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, image.width, image.height, 1, 1,
                                      DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        if (!texture && FAILED(shown.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                                    nullptr, IID_PPV_ARGS(&texture)))) return false;
        std::string why;
        auto upload = render::StillPicture::Create(shown.device, image.width, image.height, why);
        auto work = render::GpuWork::Create(shown.device, shown.queue, why);
        bool copied = false;
        if (!upload || !upload->Fill(image.pixels) || !work || !work->Run([&](ID3D12GraphicsCommandList* list) {
                copied = upload->Record(list, texture.Get());
                if (!native) return;
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Transition = {texture.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON};
                list->ResourceBarrier(1, &barrier);
            }, why) || !copied) return false;
        return true;
    }
};

}  // namespace fixture
