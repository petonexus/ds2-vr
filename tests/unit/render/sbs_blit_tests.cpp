#include "render/sbs_blit.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

}  // namespace

int main() {
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = 1280;
    texture.Height = 720;
    texture.DepthOrArraySize = texture.MipLevels = 1;
    texture.SampleDesc.Count = 1;
    texture.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    using render::SbsTransfer;
    const auto gamma = render::DescribeSbs(texture, SbsTransfer::Srgb);
    Check(gamma && gamma->eye_width == 640 && gamma->height == 720 &&
          gamma->view_format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
          "use both matching halves and an sRGB view for an encoded RGBA source");
    const auto linear = render::DescribeSbs(texture, SbsTransfer::Linear);
    Check(linear && linear->view_format == DXGI_FORMAT_R8G8B8A8_UNORM, "linear RGBA is sampled without a transfer curve");
    texture.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
    const auto bgra = render::DescribeSbs(texture, SbsTransfer::Srgb);
    Check(bgra && bgra->view_format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, "BGRA retains its own byte order and transfer");
    texture.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Check(!render::DescribeSbs(texture, SbsTransfer::Srgb), "an encoded, fully typed UNORM source cannot be reinterpreted");
    texture.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
    texture.Width = 3440;
    texture.Height = 1440;
    const auto transfer = render::SbsTransferForColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    Check(transfer == SbsTransfer::Srgb, "DXGI G22 full-range Rec.709 denotes the sRGB transfer");
    const auto ten_bit = render::DescribeSbs(texture, *transfer);
    Check(ten_bit && ten_bit->view_format == DXGI_FORMAT_R10G10B10A2_UNORM && ten_bit->decode == render::SbsDecode::Srgb &&
          ten_bit->eye_width == 1720 && ten_bit->height == 1440, "R10 SDR samples with explicit sRGB decoding before filtering");
    const auto hdr = render::SbsTransferForColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
    Check(hdr == SbsTransfer::Pq2020, "HDR10 selects the BT.2020 PQ conversion");
    const auto hdr_layout = render::DescribeSbs(texture, *hdr);
    Check(hdr_layout && hdr_layout->decode == render::SbsDecode::Pq2020 &&
          hdr_layout->view_format == DXGI_FORMAT_R10G10B10A2_UNORM, "the HDR10 path interprets typed R10 as PQ");
    Check(!render::SbsTransferForColorSpace(DXGI_COLOR_SPACE_CUSTOM), "unknown transfer functions are refused");
    texture.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    Check(!render::DescribeSbs(texture, *hdr), "an RGBA8 surface cannot enter the HDR10 path");
    texture.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    texture.Width = 1279;
    Check(!render::DescribeSbs(texture, SbsTransfer::Linear), "an odd SBS width has no exact left/right split");
    texture.Width = 1280;
    texture.DepthOrArraySize = 2;
    Check(!render::DescribeSbs(texture, SbsTransfer::Linear), "an array is not a packed side-by-side image");
    texture.DepthOrArraySize = 1;
    texture.SampleDesc.Count = 2;
    Check(!render::DescribeSbs(texture, SbsTransfer::Linear), "an unresolved multisample texture is not a normalized source");
}
