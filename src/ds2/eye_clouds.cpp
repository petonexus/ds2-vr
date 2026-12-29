#include "ds2/eye_clouds.h"

#include <cstdio>
#include <optional>
#include <string>
#include <utility>

#include "decima/clouds.h"
#include "decima/interface_texture.h"
#include "decima/tile_view.h"
#include "render/picture_band.h"

using Microsoft::WRL::ComPtr;

namespace ds2 {
namespace {

namespace clouds = decima::clouds;

// A new texture is observed for one pass before borrowing it. The marker dies with the resource,
// so a new texture at the same address cannot inherit a previous one's permission.
struct __declspec(uuid("7a4174d9-1534-4abb-b0e5-bd62df2cc02f")) CirrusRead;

struct Wide {
    clouds::Reach reach;
    clouds::Extent view;
    std::uint32_t frame;
};
std::optional<Wide> g_wide;  // the right eye of this frame; the render thread only
std::string g_told;
bool g_no_scratch = false;  // the device refused one: not every frame again

void Tell(const live::Host& host, const std::string& why) {
    if (why == g_told) return;
    g_told = why;
    host.log(("the left eye's clouds stay as the game has them: " + why).c_str());
}

// The resource behind a cloud picture, when it is one.
ComPtr<ID3D12Resource> CloudPicture(const void* texture, std::optional<std::uint32_t> frame, std::string& why) {
    const auto read = decima::ReadInterface(texture, frame);
    // Nothing is asked of the resource, not even a reference, before its methods are known to be Direct3D's.
    ComPtr<ID3D12Resource> picture = read && clouds::IsDirect3DObject(read->resource) ? read->resource : nullptr;
    if (!picture) {
        why = "no resource behind a cloud picture";
        return nullptr;
    }
    const auto desc = picture->GetDesc();
    if (!clouds::IsCloudPicture({desc.Width, desc.Height, desc.MipLevels, desc.DepthOrArraySize, static_cast<int>(desc.Dimension),
                                 static_cast<int>(desc.Format)})) {
        char said[192];
        std::snprintf(said, sizeof said, "the cloud pictures are not as seen: %llu x %u, format %d, %u mips, %u layers, dimension %d",
                      static_cast<unsigned long long>(desc.Width), static_cast<unsigned>(desc.Height), static_cast<int>(desc.Format),
                      static_cast<unsigned>(desc.MipLevels), static_cast<unsigned>(desc.DepthOrArraySize), static_cast<int>(desc.Dimension));
        why = said;
        return nullptr;
    }
    return picture;
}

}  // namespace

void ForgetWideEye() { g_wide.reset(); }

void NoteWideEye(const void* view_context, std::optional<std::uint32_t> frame) {
    g_wide.reset();
    if (!frame || !decima::tiles::IsFirstEye(view_context)) return;
    const auto reach = clouds::ReadReach(view_context);
    const auto view = clouds::ReadViewport(view_context);
    if (reach && view) g_wide = Wide{*reach, *view, *frame};
}

LeftEyeClouds::LeftEyeClouds(const live::Host& host, const void* gpu, const void* view_context, const void* target, const void* first,
                             const void* second, std::optional<std::uint32_t> frame) {
    const auto wide = std::exchange(g_wide, std::nullopt);
    if (g_no_scratch) return;
    std::string why;
    // A cancelled pair may leave a wide view behind. Texture parity alone can match two frames later.
    if (!wide || !frame || wide->frame != *frame) {
        Tell(host, "no wide eye from the same frame");
        return;
    }
    const auto reach = clouds::ReadReach(view_context);
    const auto tile = clouds::ReadViewport(view_context);
    const auto whole = clouds::ReadWidth(target);
    if (!reach || !tile || !whole) {
        Tell(host, "the reach of the eyes cannot be read");
        return;
    }
    ComPtr<ID3D12Resource> pictures[2] = {CloudPicture(first, frame, why), why.empty() ? CloudPicture(second, frame, why) : nullptr};
    if (why.empty() && pictures[0] == pictures[1]) why = "the two cloud pictures are one";
    void* raw = why.empty() ? clouds::CommandListOf(gpu) : nullptr;
    if (why.empty() && (!raw || FAILED(static_cast<IUnknown*>(raw)->QueryInterface(IID_PPV_ARGS(&list_))))) why = "no command list";
    if (!why.empty()) {
        Tell(host, why);
        return;
    }

    const auto a = pictures[0]->GetDesc(), b = pictures[1]->GetDesc();
    if (a.Width != b.Width || a.Height != b.Height) {
        Tell(host, "the two cloud pictures differ");
        return;
    }
    const auto width = static_cast<int>(a.Width);
    const auto band = clouds::BandOf(wide->reach, *reach, wide->view, *tile, width, *whole);
    if (!band) {
        Tell(host, "the band of the left eye does not fit the cloud pictures");
        return;
    }
    if (!band->from) return;  // the eye already reads its own
    const render::Band moving{static_cast<UINT>(band->from), static_cast<UINT>(band->width),
                              clouds::BandRows(target, wide->view, *tile, static_cast<unsigned>(a.Width), a.Height)};
    for (std::size_t i = 0; i < std::size(pictures); ++i) {
        auto& picture = pictures[i];
        auto* scratch = render::BandScratch(picture.Get(), moving, why);
        if (!scratch) {
            g_no_scratch = why == "no scratch for the band";  // the device's refusal, not a picture that will change
            Tell(host, why);
            return;
        }
        moved_[i] = {std::move(picture), scratch};
    }
    auto cirrus = CloudPicture(clouds::CirrusTexture(), frame, why);
    if (cirrus && cirrus != moved_[0].picture && cirrus != moved_[1].picture) {
        const auto c = cirrus->GetDesc();
        if (a.Width == c.Width && a.Height == c.Height && a.Format == c.Format) {
            UINT read = 0, bytes = sizeof read;
            if (FAILED(cirrus->GetPrivateData(__uuidof(CirrusRead), &bytes, &read))) {
                observe_ = std::move(cirrus);
                reporter_ = &host;
                context_ = gpu;
            } else if (bytes == sizeof read && read == 1) {
                if (auto* scratch = render::BandScratch(cirrus.Get(), moving, why)) {
                    moved_[2] = {std::move(cirrus), scratch};
                    layers_ = 3;
                }
            }
        }
    }
    // Once for each band: a reach that changes by a hair each frame (a zoom) would fill the log.
    static int said_from = -1, said_width = -1, said_of = -1;
    static unsigned said_rows = 0;
    if (band->from != said_from || band->width != said_width || width != said_of || moving.rows != said_rows) {
        char said[256];
        std::snprintf(said, sizeof said, "the left eye's clouds come from the band %d + %d of %d (wide %.3f %.3f over %d to %d, own %.3f %.3f over %d to %d, target %d), rows %u of %u",
                      band->from, band->width, width, wide->reach.left, wide->reach.right, wide->view.from, wide->view.to, reach->left,
                      reach->right, tile->from, tile->to, *whole, moving.rows, a.Height);
        said_from = band->from, said_width = band->width, said_of = width;
        said_rows = moving.rows;
        g_told = said;
        host.log(said);
    }
    render::MoveBandToEdge(list_.Get(), Layers(), static_cast<D3D12_RESOURCE_STATES>(clouds::kCloudPictureState), moving);
    moved_band_ = moving;
}

LeftEyeClouds::~LeftEyeClouds() {
    if (!moved_band_.width) return;
    if (observe_) {
        const UINT read = clouds::ReadsOnly(context_, observe_.Get()) ? 1u : 0u;
        if (SUCCEEDED(observe_->SetPrivateData(__uuidof(CirrusRead), sizeof read, &read)))
            reporter_->log(read ? "high clouds verified for the left eye" : "high cloud state unknown, left untouched");
    }
    render::PutEdgeBack(list_.Get(), Layers(), static_cast<D3D12_RESOURCE_STATES>(clouds::kCloudPictureState), moved_band_);
}

}  // namespace ds2
