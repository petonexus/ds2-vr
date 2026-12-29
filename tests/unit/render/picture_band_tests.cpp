// A band of a cloud picture goes to the left edge and the edge comes back, on a command list, with the picture in the same state
// before and after. Software D3D12.
#include "render/picture_band.h"

#include <string>

#include "region_bench.h"

namespace {

using bench::Check;
using bench::Pixel;

constexpr UINT kWidth = 16, kHeight = 4;
constexpr auto kReads = D3D12_RESOURCE_STATES(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

std::vector<Pixel> Numbered() {
    std::vector<Pixel> pixels;
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x) pixels.push_back(1000 + y * 100 + x);
    return pixels;
}

}  // namespace

int main() {
    bench::Gpu gpu;
    const auto numbers = Numbered();
    const render::Band band{6, 6};
    std::string why;

    const auto picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, numbers, kReads);
    auto* scratch = render::BandScratch(picture.Get(), band, why);
    Check(scratch && why.empty(), "a scratch for the band");
    const auto made = scratch->GetDesc();
    Check(made.Width == kWidth && made.Height == kHeight && made.Format == DXGI_FORMAT_R8G8B8A8_UNORM, "as big as the picture, in its format");
    Check(render::BandScratch(picture.Get(), band, why) == scratch, "the same one comes back, so a later version of the mod finds it");

    const auto other = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, numbers, kReads);
    const render::BandPair images{{{picture, scratch}, {other, render::BandScratch(other.Get(), band, why)}}};
    Check(images[1].scratch && images[1].scratch.Get() != scratch, "each picture has its own scratch");
    bench::BarrierSpy spy(gpu);
    render::MoveBandToEdge(gpu.list.Get(), images, kReads, band);
    gpu.Finish();
    D3D12_RESOURCE_STATES left{};
    Check(spy.Follows(picture.Get(), kReads, left) && left == kReads && spy.Count(picture.Get()) == 3,
          "the picture goes through copying and ends in the state it was in");
    Check(spy.Follows(scratch, D3D12_RESOURCE_STATE_COPY_SOURCE, left) && left == D3D12_RESOURCE_STATE_COPY_SOURCE,
          "the scratch rests where it began");
    auto moved = gpu.Read(picture.Get(), kReads);
    bool edge = true, rest = true;
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x) {
            if (x < band.width) edge &= moved[y * kWidth + x] == numbers[y * kWidth + band.from + x];
            else rest &= moved[y * kWidth + x] == numbers[y * kWidth + x];
        }
    Check(edge, "the left edge holds the band, the whole height");
    Check(rest, "and nothing else changed");

    spy.seen.clear();
    render::PutEdgeBack(gpu.list.Get(), images, kReads, band);
    gpu.Finish();
    Check(spy.Follows(picture.Get(), kReads, left) && left == kReads && spy.Count(picture.Get()) == 2, "the edge comes back in the state it was in");
    Check(gpu.Read(picture.Get(), kReads) == numbers, "and the picture is as it was");

    // The next frame: the same scratch again, with the picture in the same state.
    render::MoveBandToEdge(gpu.list.Get(), images, kReads, {2, 6});
    gpu.Finish();
    const auto overlap = gpu.Read(picture.Get(), kReads);
    const auto saved = gpu.Read(scratch, D3D12_RESOURCE_STATE_COPY_SOURCE);
    bool once = true;
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < 6; ++x) once &= overlap[y * kWidth + x] == numbers[y * kWidth + x + 2];
        // The first frame saved 0..11. The second only needs the union 0..7 and leaves 8..11 alone.
        for (UINT x = 0; x < 12; ++x) once &= saved[y * kWidth + x] == numbers[y * kWidth + x];
    }
    Check(once, "an overlapping band shares the saved edge instead of copying its pixels twice");
    render::PutEdgeBack(gpu.list.Get(), images, kReads, {2, 6});
    gpu.Finish();
    Check(gpu.Read(picture.Get(), kReads) == numbers, "a second time, and a band that overlaps the edge, leave it whole");

    render::MoveBandToEdge(gpu.list.Get(), images, kReads, {10, 6});
    gpu.Finish();
    const auto apart = gpu.Read(picture.Get(), kReads);
    Check(apart.front() == numbers[10] && apart[5] == numbers[15], "a disjoint band still comes from its own columns");
    render::PutEdgeBack(gpu.list.Get(), images, kReads, {10, 6});
    gpu.Finish();
    Check(gpu.Read(picture.Get(), kReads) == numbers, "a disjoint band also leaves the picture whole");

    auto high = numbers;
    for (auto& pixel : high) pixel += 100;
    const auto cirrus = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, high, kReads);
    const std::array all{images[0], images[1], render::BandPicture{cirrus, render::BandScratch(cirrus.Get(), band, why)}};
    spy.seen.clear();
    render::MoveBandToEdge(gpu.list.Get(), all, kReads, band);
    gpu.Finish();
    Check(spy.Follows(cirrus.Get(), kReads, left) && left == kReads && spy.Count(cirrus.Get()) == 3,
          "the high cloud layer moves with the other two");
    const auto upper = gpu.Read(cirrus.Get(), kReads);
    Check(upper[0] == high[6] && upper[5] == high[11] && upper[6] == high[6], "the high clouds have their own correct samples");
    render::PutEdgeBack(gpu.list.Get(), all, kReads, band);
    gpu.Finish();
    Check(gpu.Read(cirrus.Get(), kReads) == high && gpu.Read(picture.Get(), kReads) == numbers &&
              gpu.Read(other.Get(), kReads) == numbers, "all three cloud layers are restored for the next frame");

    // Only the upper rows are traced at reduced internal resolution. The
    // lower rows belong to older frames and must stay intact throughout.
    const render::Band reduced{2, 6, 2};
    render::MoveBandToEdge(gpu.list.Get(), all, kReads, reduced);
    gpu.Finish();
    for (const auto& layer : all) {
        const auto pixels = gpu.Read(layer.picture.Get(), kReads);
        const auto& before = layer.picture == cirrus ? high : numbers;
        for (UINT y = 0; y < kHeight; ++y)
            for (UINT x = 0; x < kWidth; ++x) {
                const bool moved_pixel = y < reduced.rows && x < reduced.width;
                Check(pixels[y * kWidth + x] == before[y * kWidth + x + (moved_pixel ? reduced.from : 0)],
                      "only the traced rows enter the left edge");
            }
    }
    render::PutEdgeBack(gpu.list.Get(), all, kReads, reduced);
    gpu.Finish();
    Check(gpu.Read(cirrus.Get(), kReads) == high && gpu.Read(picture.Get(), kReads) == numbers &&
              gpu.Read(other.Get(), kReads) == numbers, "moving part of the band restores all three layers");

    Check(!render::BandScratch(picture.Get(), {6, 9}, why) && !why.empty(), "a band that does not fit twice is refused");
    why.clear();
    Check(!render::BandScratch(picture.Get(), {12, 6}, why) && !why.empty(), "so is one beyond the edge");
    return 0;
}
