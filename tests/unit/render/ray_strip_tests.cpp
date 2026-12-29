// The line of light from the hand to the wheel, as the headset gets it. Software D3D12.
#include "render/ray_strip.h"

#include <cstdlib>

#include "region_bench.h"

using namespace bench;

int main() {
    Gpu gpu;
    std::string error;
    constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr auto kWide = render::RayStrip::kWide, kLong = render::RayStrip::kLong;
    for (const auto format : {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM}) {
        const auto strip = render::RayStrip::Create(gpu.device.Get(), format, error);
        Must(!!strip, "the strip is made");
        const auto image = gpu.Texture(format, kWide, kLong, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
        Check(strip->Record(gpu.list.Get(), image.Get()), "the line is drawn");
        gpu.Finish();
        const auto pixels = gpu.Read(image.Get(), kTarget);
        const auto alpha = [&](UINT x, UINT y) { return Channel(pixels[y * kWide + x], 3); };
        Check(alpha(4, 0) > 140 && alpha(4, 0) < 170, "it is seen through where it ends on the item");
        Check(alpha(4, kLong / 2) == alpha(4, 0), "as bright on most of its way");
        Check(alpha(4, kLong - 1) < 30 && alpha(4, kLong - 8) > alpha(4, kLong - 1), "and comes up softly out of the hand");
        for (UINT y = 0; y < kLong; ++y) {
            Must(!alpha(0, y) && !alpha(kWide - 1, y) && !pixels[y * kWide], "nothing shows at its rim");
            Must(alpha(1, y) < alpha(2, y) && alpha(1, y) == alpha(kWide - 2, y) && alpha(2, y) == alpha(kWide - 3, y), "and its sides are soft and alike");
        }
        const auto at = pixels[4];
        Check(Channel(at, 2) > Channel(at, 1) && Channel(at, 1) > Channel(at, 0), "it has the cyan of the panel");
        const auto other = gpu.Texture(format, 64, 64, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
        Check(!strip->Record(gpu.list.Get(), other.Get()), "an image of another size is left alone");
    }
}
