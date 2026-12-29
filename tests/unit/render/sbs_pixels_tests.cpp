// The colour of each eye's copy, on the GPU: what the shader writes for HDR10 (PQ, BT.2020) and for an sRGB picture of 10
// bits, in each of the two eyes. Software D3D12: no graphics card needed.
#include "render/sbs_blit.h"
#include "xr/session.h"

#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kEye = 1792, kRows = 4;  // one eye at the width used with frame generation

// A step that has to work for the rest to mean anything.
void Must(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    std::fflush(stdout);
    std::_Exit(1);
}

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        std::fflush(stdout);
        std::_Exit(1);
    }
}

UINT64 Align(UINT64 value, UINT64 to) { return (value + to - 1) / to * to; }

struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 value = 0;

    Gpu() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> software;
        const D3D12_COMMAND_QUEUE_DESC description{};
        Must(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
                  SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
                  SUCCEEDED(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
                  SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
                  SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))) &&
                  SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))),
              "software D3D12");
    }

    // Runs what was recorded, waits for it, and opens the list again.
    void Finish() {
        ID3D12CommandList* lists[]{list.Get()};
        Must(SUCCEEDED(list->Close()), "the list closes");
        queue->ExecuteCommandLists(1, lists);
        queue->Signal(fence.Get(), ++value);
        while (fence->GetCompletedValue() < value) Sleep(1);
        Must(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)), "the list opens again");
    }

    ComPtr<ID3D12Resource> Texture(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
        ComPtr<ID3D12Resource> texture;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        Must(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&texture))),
              "a texture");
        return texture;
    }

    ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_STATES state) {
        ComPtr<ID3D12Resource> buffer;
        const D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                 D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        Must(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&buffer))),
              "a buffer");
        return buffer;
    }
};

D3D12_RESOURCE_DESC Image(DXGI_FORMAT format, UINT width, UINT slices, D3D12_RESOURCE_FLAGS flags, UINT rows = kRows) {
    return {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, rows, static_cast<UINT16>(slices), 1, format, {1, 0},
            D3D12_TEXTURE_LAYOUT_UNKNOWN, flags};
}

D3D12_TEXTURE_COPY_LOCATION Slice(ID3D12Resource* texture, UINT subresource) {
    D3D12_TEXTURE_COPY_LOCATION place{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    place.SubresourceIndex = subresource;
    return place;
}

D3D12_TEXTURE_COPY_LOCATION Rows(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& layout) {
    D3D12_TEXTURE_COPY_LOCATION place{buffer, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    place.PlacedFootprint = layout;
    return place;
}

// The codes of one colour, which fills one half of the source unless the two colours alternate.
struct Half { std::uint32_t r, g, b; };

ComPtr<ID3D12Resource> Source(Gpu& gpu, Half left, Half right, bool stripes = false,
                            DXGI_FORMAT format = DXGI_FORMAT_R10G10B10A2_UNORM, UINT half_width = kEye, UINT rows = kRows,
                            bool alternate_rows = false, Half (*pattern)(UINT, UINT) = nullptr) {
    const auto desc = Image(format, 2 * half_width, 1, D3D12_RESOURCE_FLAG_NONE, rows);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 total = 0;
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
    auto upload = gpu.Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
    std::uint8_t* bytes = nullptr;
    Must(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the upload buffer maps");
    for (UINT row = 0; row < rows; ++row) {
        for (UINT x = 0; x < 2 * half_width; ++x) {
            const bool first = (x < half_width) != (stripes && (x & 1));
            const auto half = pattern ? pattern(x, row) : (first != (alternate_rows && (row & 1)) ? left : right);
            const std::uint32_t pixel = format == DXGI_FORMAT_R8G8B8A8_TYPELESS
                ? half.r | (half.g << 8) | (half.b << 16) | (255u << 24)
                : half.r | (half.g << 10) | (half.b << 20) | (3u << 30);
            std::memcpy(bytes + layout.Offset + row * layout.Footprint.RowPitch + x * 4, &pixel, 4);
        }
    }
    upload->Unmap(0, nullptr);
    auto texture = gpu.Texture(desc, D3D12_RESOURCE_STATE_COPY_DEST);
    const auto to = Slice(texture.Get(), 0), from = Rows(upload.Get(), layout);
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Finish();
    return texture;
}

struct Pixel { int r, g, b, a = 255; };

// Over every picture without a border, in order (FNV-1a). Printed, so that two builds can be held against each other to the last bit.
std::uint64_t g_all = 0xcbf29ce484222325;
unsigned g_pictures = 0;

// The two eyes' pictures after the shader, as the 8-bit sRGB bytes that the headset would be given.
std::vector<Pixel> Eyes(Gpu& gpu, ID3D12Resource* source, DXGI_COLOR_SPACE_TYPE space, UINT width = kEye, bool plane = false,
                        float sharpness = 65, const render::MagazineView* magazines = nullptr, const xr::DrawnEyes* drawn = nullptr,
                        UINT border_x = 0, UINT border_y = 0, const std::array<xr::BorderPart, 2>* around = nullptr, bool scope = false) {
    std::string error;
    const auto transfer = render::SbsTransferForColorSpace(space);
    const UINT rows = source->GetDesc().Height, slices = plane ? 1 : 2;
    auto blit = render::SbsBlit::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, rows, error);
    Must(transfer && blit, "the blit starts");
    const auto view = plane ? blit->BindPlane(source, *transfer, error) : blit->Bind(source, *transfer, error);
    Must(view != nullptr, "the picture is bound");

    const UINT wide = width + 2 * border_x, tall = rows + 2 * border_y;
    const auto desc = Image(DXGI_FORMAT_R8G8B8A8_TYPELESS, wide, 2, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, tall);
    auto eyes = gpu.Texture(desc, D3D12_RESOURCE_STATE_RENDER_TARGET);
    render::SbsCopy recorded{};
    Must(blit->Record(gpu.list.Get(), *view, eyes.Get(), error, 1, sharpness, magazines, &recorded, drawn, around, scope), "the eyes are drawn");
    const bool pair = magazines && !plane && magazines->eyes.poses && magazines->items.pickup;
    Check(recorded.fresh_eyes == (pair && magazines->items.fresh && magazines->items.fresh->position.z < 0 ? 3u : 0u) &&
          recorded.empty_eyes == (pair && magazines->items.empty ? 3u : 0u),
          "the stereo receipt excludes flat, behind and unlocated magazine models");
    const bool exact = !plane && source->GetDesc().Width == 2 * width;
    Check(recorded.views == slices && recorded.source.eye_width * slices == source->GetDesc().Width &&
          recorded.width == width && recorded.height == rows && recorded.PixelMatched() == exact,
          "the reported copy has the actual source and destination geometry");
    const auto percent = std::isfinite(sharpness) ? std::clamp(sharpness, 0.f, 100.f) : 65.f;
    Check(recorded.detail_percent == (exact ? percent : 0), "a requested slider is not a filter on a resampled or flat draw");
    if (*transfer == render::SbsTransfer::Pq2020)
        Check(recorded.source.decode == render::SbsDecode::Pq2020, "the copy identifies the PQ transfer");
    if (*transfer == render::SbsTransfer::Srgb && exact && source->GetDesc().Format == DXGI_FORMAT_R8G8B8A8_TYPELESS)
        Check(recorded.source.decode == render::SbsDecode::Srgb, "the copy records the raw sRGB path, not the default format");
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {eyes.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_RENDER_TARGET,
                          D3D12_RESOURCE_STATE_COPY_SOURCE};
    gpu.list->ResourceBarrier(1, &barrier);

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout[2]{};
    UINT64 total = 0;
    gpu.device->GetCopyableFootprints(&desc, 0, slices, 0, layout, nullptr, nullptr, &total);
    auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
    for (UINT eye = 0; eye < slices; ++eye) {
        const auto to = Rows(readback.Get(), layout[eye]), from = Slice(eyes.Get(), eye);
        gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    gpu.Finish();

    std::uint8_t* bytes = nullptr;
    Must(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the readback maps");
    std::vector<Pixel> pixels;  // eye 0 then eye 1, row by row
    for (UINT eye = 0; eye < slices; ++eye) {
        for (UINT y = 0; y < tall; ++y) {
            for (UINT x = 0; x < wide; ++x) {
                const auto* at = bytes + layout[eye].Offset + y * layout[eye].Footprint.RowPitch + x * 4;
                pixels.push_back({at[0], at[1], at[2], at[3]});
            }
        }
    }
    readback->Unmap(0, nullptr);
    if (!border_x && !border_y) {
        ++g_pictures;
        for (const auto& p : pixels) for (const int part : {p.r, p.g, p.b}) g_all = (g_all ^ static_cast<unsigned>(part)) * 0x100000001b3;
    }
    return pixels;
}

// Every pixel of one eye, so a texel borrowed from the other eye at the seam shows too.
bool Whole(const std::vector<Pixel>& pixels, UINT eye, Pixel want, int tolerance) {
    for (UINT i = eye * kEye * kRows; i < (eye + 1) * kEye * kRows; ++i) {
        if (std::abs(pixels[i].r - want.r) > tolerance || std::abs(pixels[i].g - want.g) > tolerance ||
            std::abs(pixels[i].b - want.b) > tolerance) return false;
    }
    return true;
}

void MagazinePixels(Gpu& gpu) {
    constexpr UINT n = 512;
    const auto black = Source(gpu, {}, {}, false, DXGI_FORMAT_R10G10B10A2_UNORM, n, n);
    constexpr auto srgb = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const XrFovf fov{-.65f, .65f, .65f, -.65f};
    xr::DrawnEyes views{{fov, fov}, std::array<XrPosef, 2>{XrPosef{{0, 0, 0, 1}, {-.032f, 0, 0}},
                                                        XrPosef{{0, 0, 0, 1}, {.032f, 0, 0}}}};
    core::Magazines props{1, true};
    props.fresh = core::Pose{{0, .38f, 0, .9249865f}, {-.13f, -.12f, -.54f}};
    props.empty = core::Pose{props.fresh->orientation, {.13f, -.12f, -.54f}};
    render::MagazineView view{props, views, .064f};
    auto show = [&](bool plane = false) { return Eyes(gpu, black.Get(), srgb, n, plane, 65, &view); };
    const auto pixels = show();
    int previous = 0;
    for (UINT eye = 0; eye < 2; ++eye) {
        int left = 0, right = 0, brass = 0, wrong = 0, sum = 0, band = 0, false_band = 0;
        for (UINT y = 0; y < n; ++y) for (UINT x = 0; x < n; ++x) {
            const auto p = pixels[(eye * n + y) * n + x];
            if (!p.r && !p.g && !p.b) continue;
            if (x < n / 2) { ++left; sum += static_cast<int>(x); }
            else ++right;
            if (p.r > 105 && p.r > p.b * 2) ++(x < n / 2 ? brass : wrong);
            if (p.g > 115 && p.b > 115 && p.g > 2 * p.r) ++(x < n / 2 ? band : false_band);
        }
        Check(left > 900 && right > 900 && brass > 6 && !wrong, "both objects, only the spare shows brass");
        Check(100 * band >= 6 * left && !false_band, "only the spare has a readable turquoise stripe in each eye");
        if (eye) Check(previous - sum / left >= 36 && previous - sum / left <= 45, "eye disparity agrees with the hand depth");
        previous = sum / left;
    }
    auto dark = [](const auto& image) {
        return std::ranges::all_of(image, [](Pixel p) { return !p.r && !p.g && !p.b; });
    };
    Check(dark(show(true)), "no magazine on a flat screen");
    const auto alpha_is = [](const auto& image, int alpha) {
        return std::ranges::all_of(image, [&](Pixel p) { return p.a == (p.r || p.g || p.b ? alpha : 255); });
    };
    Check(alpha_is(pixels, 255), "a magazine is as solid as the picture");
    view.bare = true;
    Check(alpha_is(show(), 0), "before a dense middle comes over the picture, a magazine is marked so that it stays bare");
    view.bare = false;
    view.separation = 0;
    const auto zero = show();
    Check(!dark(zero) && std::equal(zero.begin(), zero.begin() + n*n, zero.begin() + n*n,
          [](Pixel a, Pixel b) { return a.r == b.r && a.g == b.g && a.b == b.b; }), "zero separation matches the game control");
    view.separation = .064f;
    props.fresh->position.z = .54f;
    props.empty.reset();
    Check(dark(show()), "nothing behind the viewer");
    props.fresh->position.z = -.54f;
    views.poses.reset();
    Check(dark(show()), "nothing on an unlocated pair");
}

void HalfWidthPlane(Gpu& gpu, DXGI_COLOR_SPACE_TYPE space, Half reference_white) {
    // Preserve the headset's full row count to expose rounding from a UV round trip. Only a few columns are needed.
    constexpr UINT width = 8, rows = 2016;
    constexpr Half black{}, peak{1023, 1023, 1023};
    constexpr auto format = DXGI_FORMAT_R10G10B10A2_UNORM;
    const auto lines = Source(gpu, black, peak, false, format, width, rows, true);
    const auto plane = Eyes(gpu, lines.Get(), space, width, true);
    Must(plane.size() == width * rows, "the plane fills one slice");
    int brightest_black = 0, darkest_white = 255;
    for (UINT y = 0; y < rows; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const auto p = plane[y * width + x];
            if ((x < width / 2) != bool(y & 1)) brightest_black = std::max({brightest_black, p.r, p.g, p.b});
            else darkest_white = std::min({darkest_white, p.r, p.g, p.b});
        }
    }
    std::printf("2:1 plane, space %u: darkest white %d, brightest black %d\n", static_cast<UINT>(space), darkest_white, brightest_black);
    Check(brightest_black == 0 && darkest_white >= 253, "a plane at half width never borrows light from a neighbouring row");
    // Each adjacent pair holds black and reference white. The linear average is half of reference white, sRGB code 188.
    const auto stripes = Source(gpu, black, reference_white, true, format, width);
    const auto mixed = Eyes(gpu, stripes.Get(), space, width, true);
    Check(std::ranges::all_of(mixed, [](Pixel p) {
        return std::abs(p.r - 188) <= 2 && std::abs(p.g - 188) <= 2 && std::abs(p.b - 188) <= 2;
    }), "the two columns of a plane average in linear light before tone mapping");
}

void BrightTerrain(Gpu& gpu) {
    constexpr auto hdr = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    constexpr Half slope{555, 555, 555}, sky{670, 670, 670};  // PQ for 140 and 409 cd/m2
    const auto picture = Source(gpu, slope, sky);
    const auto stereo = Eyes(gpu, picture.Get(), hdr);
    const int range = stereo[kEye * kRows].r - stereo[0].r;
    Check(range >= 36 && range <= 40, "retain contrast between sunlit snow and the bright horizon");
    Check(Whole(stereo, 0, {211, 211, 211}, 2) && Whole(stereo, 1, {249, 249, 249}, 2),
          "diffuse highlights keep their hue and stay in range in both eyes");
    const auto reversed = Source(gpu, sky, slope);
    const auto swapped = Eyes(gpu, reversed.Get(), hdr);
    Check(Whole(swapped, 0, {249, 249, 249}, 2) && Whole(swapped, 1, {211, 211, 211}, 2),
          "the same curve applies to either eye without borrowing across the seam");
    // Neutral patches near the shaded and lit rock percentiles in a full slope-2 eye.
    // 51 and 130 cd/m2 are about 138 and 209 in the flat transfer.
    const auto rock = Source(gpu, {453, 453, 453}, {547, 547, 547});
    const auto mountain = Eyes(gpu, rock.Get(), hdr);
    const int span = mountain[kEye * kRows].r - mountain[0].r;
    Check(span >= 69 && span <= 73, "retain the tonal range of shaded and lit rock below the HDR knee");
    Check(Whole(mountain, 0, {138, 138, 138}, 1) && Whole(mountain, 1, {208, 208, 208}, 1),
          "retain rock midtones without raising the shadows");
    const auto snow = Source(gpu, {600, 600, 600}, {620, 620, 620});  // 215 and 258 cd/m2
    const auto highlights = Eyes(gpu, snow.Get(), hdr);
    Check(Whole(highlights, 0, {240, 240, 240}, 1) && Whole(highlights, 1, {244, 244, 244}, 1),
          "preserve the roll-off on bright snow above the knee");
    const auto flat = Eyes(gpu, picture.Get(), hdr, 2 * kEye, true);
    Check(std::abs(flat[3].r - 217) <= 1 && std::abs(flat[kEye + 3].r - 250) <= 1,
          "flat HDR planes keep the original curve");
    const auto sdr = Source(gpu, {889, 889, 889}, {1001, 1001, 1001});
    const auto daylight = Eyes(gpu, sdr.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    Check(Whole(daylight, 0, {222, 222, 222}, 1) && Whole(daylight, 1, {250, 250, 250}, 1),
          "10-bit SDR highlights retain their native exposure");
}

void FineDetail(Gpu& gpu) {
    // A small contrast change between soft stripes should survive the headset transfer.
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    auto soft = Source(gpu, {488, 488, 488}, {536, 536, 536}, true);
    const auto enhanced = Eyes(gpu, soft.Get(), sdr);
    const auto plain = Eyes(gpu, soft.Get(), sdr, kEye, false, 0);
    const auto high = Eyes(gpu, soft.Get(), sdr, kEye, false, 100);
    for (UINT eye = 0; eye != 2; ++eye) {
        const auto at = kEye * kRows * eye + kEye;
        const int dark = enhanced[at + 10 + eye].r;
        const int light = enhanced[at + 11 + eye].r;
        const auto sample = at+10+eye;
        Check(std::abs(plain[sample].r-122)<=1 && std::abs(plain[sample+1].r-134)<=1,
              "zero detail leaves both sources intact");
        Check(high[sample+1].r-high[sample].r > light-dark && light-dark > plain[sample+1].r-plain[sample].r,
              "the slider changes contrast without a render-size change");
        Check(light - dark >= 15 && light - dark <= 24, "improve a twelve-code soft edge in each eye without doubling its contrast");
        Check(std::abs(light + dark - 255) <= 2, "the soft stripe mean is unchanged");
    }
    auto seam = Source(gpu, {494, 494, 494}, {529, 529, 529});
    auto apart = Eyes(gpu, seam.Get(), sdr);
    Check(Whole(apart, 0, {123, 123, 123}, 1) && Whole(apart, 1, {132, 132, 132}, 1), "the stereo filter never borrows across the seam");
    const auto panel = Eyes(gpu, soft.Get(), sdr, 2 * kEye, true);
    Check(std::abs(panel[10].r - 122) <= 1 && std::abs(panel[11].r - 134) <= 1, "1:1 menus keep original edge contrast");
    auto pq = Source(gpu, {440, 440, 440}, {460, 460, 460}, true);
    const auto detail = Eyes(gpu, pq.Get(), DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
    for (UINT eye = 0; eye != 2; ++eye) {
        const auto at = kEye * kRows * eye + kEye + eye;
        const int dark = detail[at + 10].r, light = detail[at + 11].r;
        Check(light - dark >= 16 && light - dark <= 24, "HDR detail survives PQ conversion in each eye");
        Check(std::abs(light + dark - 271) <= 2, "HDR soft edges preserve their average brightness");
    }
}

void SoftDiagonal(Gpu& gpu) {
    // Both axes cross a blurred contour. Mirror the second eye so each side of the slope changes sign.
    const auto diagonal = [](UINT x, UINT y) {
        constexpr UINT codes[]{100, 103, 112, 115};
        const auto level = codes[(y + (x < kEye ? x : 2 * kEye - 1 - x)) % 4];
        return Half{level, level, level};
    };
    const auto ramp = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye, kRows, false, diagonal);
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto plain = Eyes(gpu, ramp.Get(), sdr, kEye, false, 0);
    const auto filtered = Eyes(gpu, ramp.Get(), sdr);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto at = (eye * kRows + 1) * kEye;
        const auto a = at + (eye ? kEye - 5 : 4), b = at + (eye ? kEye - 6 : 5);
        Check(plain[a].r == 103 && plain[b].r == 112, "zero sharpness preserves the sampled slope");
        std::printf("soft diagonal in eye %u: %d to %d\n", eye, filtered[a].r, filtered[b].r);
        Check(filtered[a].r == 101 && filtered[b].r == 114,
              "restore two codes per side of a soft diagonal without overshooting either endpoint");
    }
}

void HardOutline(Gpu& gpu) {
    // A rock against the sky, softened by one texel on each side of the outline, which falls at another column in each eye.
    const auto outline = [](UINT x, UINT) {
        constexpr UINT codes[]{60, 60, 60, 90, 160, 190, 190, 190, 190, 160, 90, 60};
        const auto level = codes[x % 12];
        return Half{level, level, level};
    };
    const auto rock = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye, kRows, false, outline);
    // One speck of eight codes on even ground, in each eye.
    const auto lone = [](UINT x, UINT y) {
        const UINT level = y == 1 && x % kEye == 40 ? 120 : 112;
        return Half{level, level, level};
    };
    const auto speck = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye, kRows, false, lone);
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto filtered = Eyes(gpu, rock.Get(), sdr);
    const auto grain = Eyes(gpu, speck.Get(), sdr, kEye, false, 100);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto row = (eye * kRows + 1) * kEye;
        // Whole outlines only: twelve columns from the first one that starts in this eye.
        const auto start = row + 12 - (eye * kEye) % 12;
        int low = 255, high = 0;
        for (UINT x = 0; x < 120; ++x) {
            low = std::min(low, filtered[start + x].r);
            high = std::max(high, filtered[start + x].r);
        }
        const int dark = filtered[start + 3].r, light = filtered[start + 4].r;
        std::printf("hard outline in eye %u: %d to %d, plateaus down to %d and up to %d\n", eye, dark, light, low, high);
        Check(light - dark >= 80, "a hard outline gets steeper by a tenth or more");
        Check(low >= 55 && high <= 195, "and leaves no visible rim on the dark or the bright side");
        Check(grain[row + 40].r > 120 && grain[row + 40].r <= 123, "a lone speck is hardly raised, even with the slider at its end");
    }
}

void MiddleOfTheView(Gpu& gpu) {
    // The same soft outline all over both eyes. Straight ahead lies right of the middle of the left eye and left of it in the right.
    const auto outline = [](UINT x, UINT) {
        constexpr UINT codes[]{60, 60, 60, 90, 160, 190, 190, 190, 190, 160, 90, 60};
        const auto level = codes[x % kEye % 12];
        return Half{level, level, level};
    };
    const auto rock = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye, kRows, false, outline);
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    xr::DrawnEyes drawn{};
    drawn.poses.emplace();
    drawn.fov = {XrFovf{-.9425f, .6981f, .01f, -.01f}, XrFovf{-.6981f, .9425f, .01f, -.01f}};
    const auto even = Eyes(gpu, rock.Get(), sdr), seen = Eyes(gpu, rock.Get(), sdr, kEye, false, 65, nullptr, &drawn);
    const auto off = Eyes(gpu, rock.Get(), sdr, kEye, false, 0, nullptr, &drawn);
    const auto step = [](const std::vector<Pixel>& image, UINT eye, double part) {
        const UINT from = (eye * kRows + 1) * kEye + static_cast<UINT>(part * kEye) / 12 * 12;
        return image[from + 4].r - image[from + 3].r;
    };
    for (UINT eye = 0; eye < 2; ++eye) {
        const double ahead = eye ? .379 : .621;
        std::printf("middle of eye %u: a step of %d, at its rims %d and %d, elsewhere %d\n", eye, step(seen, eye, ahead), step(seen, eye, .02),
                    step(seen, eye, .96), step(even, eye, ahead));
        Check(step(seen, eye, ahead) >= step(even, eye, ahead) + 4, "an outline straight ahead is steeper");
        Check(step(seen, eye, .02) == step(even, eye, .02) && step(seen, eye, .96) == step(even, eye, .96), "the rims stay as they were");
        Check(step(off, eye, ahead) == 70, "zero sharpness is off in the middle too");
        int last = step(seen, eye, ahead), most = 0;
        for (double part = ahead; part < .97; part += .01) {
            const int now = step(seen, eye, part);
            most = std::max(most, std::abs(now - last));
            last = now;
        }
        Check(most <= 2, "no border shows around the middle");
    }
}

// An image with a border round the eyes: the picture inside keeps every pixel, and past its edge its own colours go on.
void Border(Gpu& gpu) {
    constexpr UINT width = 96, rows = 64, x = 24, y = 8, wide = width + 2 * x, tall = rows + 2 * y;
    // The left eye is red, the right one blue, and both get brighter from the left to the right and have a mark that is no gradient.
    const auto scene = [](UINT at, UINT row) {
        const std::uint32_t level = 90 + at % width + (at % 7 == 3 && row % 5 == 2 ? 40 : 0);
        return at < width ? Half{level, 40, 0} : Half{0, 40, level};
    };
    const auto rock = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, width, rows, false, scene);
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto plain = Eyes(gpu, rock.Get(), sdr, width), framed = Eyes(gpu, rock.Get(), sdr, width, false, 65, nullptr, nullptr, x, y);
    int changed = 0, dark = 0, foreign = 0, torn = 0;
    for (UINT eye = 0; eye < 2; ++eye) for (UINT row = 0; row < tall; ++row) for (UINT at = 0; at < wide; ++at) {
        const auto seen = framed[(eye * tall + row) * wide + at];
        const bool inside = at >= x && at < x + width && row >= y && row < y + rows;
        if (inside) {
            const auto was = plain[(eye * rows + row - y) * width + at - x];
            changed += seen.r != was.r || seen.g != was.g || seen.b != was.b;
            continue;
        }
        const int own = eye ? seen.b : seen.r, other = eye ? seen.r : seen.b;
        dark += own < 60, foreign += other > 8;
        // The level at the edge is the one that the border begins with.
        const int edge = 90 + static_cast<int>(std::clamp(at, x, x + width - 1) - x);
        torn += (at + 2 >= x && at <= x + width + 1) && std::abs(own - edge) > 24;
    }
    std::printf("border: %d pixels of the picture changed, %d dark, %d of the other eye, %d torn at the edge\n", changed, dark, foreign, torn);
    Check(changed == 0, "a border leaves every pixel of the picture as it was");
    Check(dark == 0, "nothing black stands around the picture");
    Check(foreign == 0, "the border takes nothing from the other eye");
    Check(torn == 0, "the picture's own colours go on past its edge");
    // Only what the eyes can see of it is drawn, and it looks the same there. The rest is black, and so is all of it for a head that is still.
    const std::array<xr::BorderPart, 2> parts{{{9, 3, 0, 0}, {0, 0, 40, 2}}}, nothing{};
    for (const auto* around : {&parts, &nothing}) {
        const auto some = Eyes(gpu, rock.Get(), sdr, width, false, 65, nullptr, nullptr, x, y, around);
        int wrong = 0;
        for (UINT eye = 0; eye < 2; ++eye) for (UINT row = 0; row < tall; ++row) for (UINT at = 0; at < wide; ++at) {
            const auto& part = (*around)[eye];
            const bool drawn = at + part.left >= x && at < x + width + part.right && row + part.top >= y && row < y + rows + part.bottom;
            const auto seen = some[(eye * tall + row) * wide + at], all = framed[(eye * tall + row) * wide + at];
            wrong += drawn ? seen.r != all.r || seen.g != all.g || seen.b != all.b : seen.r || seen.g || seen.b;
        }
        Check(wrong == 0, around->front().any() ? "the parts of a border that are asked for are drawn, and nothing else" : "no border for a head that is still");
    }
    // A scope is one picture for both eyes, the right one's, and black all around.
    const auto scope = Eyes(gpu, rock.Get(), sdr, width, false, 65, nullptr, nullptr, x, y, nullptr, true);
    bool one = true, night = true;
    for (UINT eye = 0; eye < 2; ++eye) for (UINT row = 0; row < tall; ++row) for (UINT at = 0; at < wide; ++at) {
        const auto seen = scope[(eye * tall + row) * wide + at], right = framed[(tall + row) * wide + at];
        if (at >= x && at < x + width && row >= y && row < y + rows) one &= seen.r == right.r && seen.g == right.g && seen.b == right.b;
        else night &= !seen.r && !seen.g && !seen.b;
    }
    Check(one, "a scope shows the right eye's picture to both");
    Check(night, "and nothing of it past its edge");
    // A flat picture is shown without its border. Beside it stand two pixels of its own colour, for a headset that mixes in its neighbours.
    const auto menu = Eyes(gpu, Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, width / 2, rows, false, [](UINT, UINT) { return Half{200, 200, 200}; }).Get(),
                           sdr, width, true, 65, nullptr, nullptr, x, y);
    bool beside = true, beyond = true;
    for (UINT row = 0; row < tall; ++row) for (UINT at = 0; at < wide; ++at) {
        const bool close = at + 2 >= x && at < x + width + 2 && row + 2 >= y && row < y + rows + 2;
        const auto seen = menu[row * wide + at];
        (close ? beside : beyond) &= close ? seen.r > 190 && seen.g > 190 : !seen.r && !seen.g && !seen.b;
    }
    Check(beside && beyond, "nothing of another picture stands beside a menu");
    // The development switch: black as before the border, or a colour that no scene has.
    std::atomic<double> how{0};
    for (const int loud : {0, 2}) {
        how = loud;
        render::SbsBlit::border = &how;
        const auto painted = Eyes(gpu, rock.Get(), sdr, width, false, 65, nullptr, nullptr, x, y);
        render::SbsBlit::border = nullptr;
        const int wanted = loud ? 255 : 0;
        bool all = true, kept = true;
        for (UINT eye = 0; eye < 2; ++eye) for (UINT row = 0; row < tall; ++row) for (UINT at = 0; at < wide; ++at) {
            const auto seen = painted[(eye * tall + row) * wide + at], was = framed[(eye * tall + row) * wide + at];
            if (at >= x && at < x + width && row >= y && row < y + rows) kept &= seen.r == was.r && seen.g == was.g && seen.b == was.b;
            else all &= seen.r == wanted && seen.g == 0 && seen.b == wanted;
        }
        Check(all && kept, loud ? "own.border 2 paints the border magenta and nothing else" : "own.border 0 paints the border black and nothing else");
    }
}

// The place of a post that leans, two texels wide and one step to the side in every six rows, as the game draws it.
constexpr UINT kPost = 700, kPostRows = 48;
bool OnPost(UINT x, UINT y) { return x % kEye >= kPost + y / 6 && x % kEye < kPost + y / 6 + 2; }

void NightLine(Gpu& gpu) {
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto lit = [](UINT x, UINT y) { const UINT level = OnPost(x, y) ? 140 : 25; return Half{level, level, level}; };
    const auto dim = [](UINT x, UINT y) { const UINT level = OnPost(x, y) ? 75 : 25; return Half{level, level, level}; };
    const auto dark = [](UINT x, UINT y) { const UINT level = OnPost(x, y) ? 60 : 190; return Half{level, level, level}; };
    // Looked at: the post stands straight ahead in both eyes, where the last copy gives more detail.
    xr::DrawnEyes ahead{};
    ahead.poses.emplace();
    ahead.fov = {XrFovf{-.6655f, .8821f, .02f, -.02f}, XrFovf{-.6655f, .8821f, .02f, -.02f}};
    // The longest step of the post's middle from one row to the next, away from the ends of the picture.
    const auto step = [&](Half (*post)(UINT, UINT), int ground, UINT eye, const xr::DrawnEyes* seen) {
        const auto source = Source(gpu, {}, {}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye, kPostRows, false, post);
        const auto image = Eyes(gpu, source.Get(), sdr, kEye, false, 65, nullptr, seen);
        double before = 0, most = 0;
        for (UINT y = 12; y < kPostRows - 12; ++y) {
            double sum = 0, place = 0;
            for (UINT x = kPost - 10; x < kPost + 20; ++x) {
                const double weight = std::abs(image[(eye * kPostRows + y) * kEye + x].r - ground);
                sum += weight;
                place += weight * x;
            }
            if (y > 12) most = std::max(most, std::abs(place / sum - before));
            before = place / sum;
        }
        return most;
    };
    for (UINT eye = 0; eye < 2; ++eye) for (const auto* seen : {static_cast<const xr::DrawnEyes*>(nullptr), static_cast<const xr::DrawnEyes*>(&ahead)}) {
        const double night = step(lit, 25, eye, seen), faint = step(dim, 25, eye, seen), day = step(dark, 190, eye, seen);
        std::printf("a leaning post in eye %u, %s: steps of %.2f texels at night, %.2f when dim, %.2f by day\n", eye,
                    seen ? "looked at" : "at the side", night, faint, day);
        Check(night < .6, "a bright post at night leans without steps");
        Check(faint < .85, "a dim one has smaller steps than the game's");
        Check(day > .9, "a dark one by day stays as sharp as it was");
    }
}

void PreserveDetailColor(Gpu& gpu) {
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    // Same scene in the two normal presentation formats. Both carry the same sRGB transfer.
    const auto eight = Source(gpu, {40, 40, 40}, {63, 63, 63}, true, DXGI_FORMAT_R8G8B8A8_TYPELESS);
    const auto ten = Source(gpu, {160, 160, 160}, {253, 253, 253}, true);
    const auto a = Eyes(gpu, eight.Get(), sdr, kEye, false, 100);
    const auto b = Eyes(gpu, ten.Get(), sdr, kEye, false, 100);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto at = (eye * kRows + 1) * kEye + 10 + eye;
        const int gap8 = a[at + 1].r - a[at].r, gap10 = b[at + 1].r - b[at].r;
        std::printf("sRGB detail by storage depth, eye %u: 8-bit %d, 10-bit %d\n", eye, gap8, gap10);
        Check(gap10 > 26 && std::abs(gap8 - gap10) <= 2, "sRGB detail gain agrees across storage depths");
    }
}

void PreserveDetailGamut(Gpu& gpu) {
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto stripe = Source(gpu, {980, 455, 455}, {1018, 500, 500}, true);
    const auto image = Eyes(gpu, stripe.Get(), sdr, kEye, false, 100);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto at = (eye * kRows + 1) * kEye + 11 + eye;
        const auto p = image[at];
        // Enhancing 1018/500/500 can increase each channel by only 1023/1018 before red reaches white.
        // At the sRGB target this leaves green and blue within one code of 125.
        std::printf("detail at the color boundary, eye %u: %d/%d/%d\n", eye, p.r, p.g, p.b);
        Check(p.r == 255 && std::abs(p.g - 125) <= 1 && p.b == p.g,
              "detail at the gamut limit scales the whole color without clipping one channel");
    }
}

}  // namespace

int main() {
    Gpu gpu;
    MagazinePixels(gpu);
    FineDetail(gpu);
    SoftDiagonal(gpu);
    HardOutline(gpu);
    MiddleOfTheView(gpu);
    NightLine(gpu);
    BrightTerrain(gpu);
    // HDR10 as ST 2084 codes: 100, 203 and 1000 cd/m2, then a Rec.2020 red of 100 cd/m2.
    constexpr Half nits100{520, 520, 520}, nits203{594, 594, 594}, nits1000{769, 769, 769}, red{520, 0, 0};
    const auto hdr10 = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    HalfWidthPlane(gpu, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, {1023, 1023, 1023});
    HalfWidthPlane(gpu, hdr10, nits203);

    auto picture = Source(gpu, nits100, nits1000);
    auto eyes = Eyes(gpu, picture.Get(), hdr10);
    Check(Whole(eyes, 0, {186, 186, 186}, 4), "HDR10 at 100 cd/m2 is the left eye's mid tone, all of it");
    Check(Whole(eyes, 1, {253, 253, 253}, 4), "HDR10 at 1000 cd/m2 rolls off to the right eye's near white, all of it");

    picture = Source(gpu, red, nits203);
    eyes = Eyes(gpu, picture.Get(), hdr10);
    Check(Whole(eyes, 0, {203, 0, 53}, 5), "a saturated BT.2020 red is brought inside the BT.709 gamut");
    Check(Whole(eyes, 1, {240, 240, 240}, 4), "HDR10 at the reference white of 203 cd/m2 stands a little under white");

    // An sRGB picture in 10 bits is decoded by the shader before it filters, and encoded again by the eye's own format.
    picture = Source(gpu, {256, 256, 256}, {767, 767, 767});
    eyes = Eyes(gpu, picture.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    Check(Whole(eyes, 0, {64, 64, 64}, 2) && Whole(eyes, 1, {191, 191, 191}, 2),
          "an sRGB picture of 10 bits keeps its value in each eye");

    // At 1:1 a black pixel next to 10,000 cd/m2 must not pick up even a fraction of the neighbour.
    picture = Source(gpu, {0, 0, 0}, {1023, 1023, 1023}, true);
    eyes = Eyes(gpu, picture.Get(), hdr10);
    int black = 0, white = 255;
    for (UINT eye = 0; eye < 2; ++eye) {
        for (UINT x = 0; x < kEye; ++x) {
            const auto& pixel = eyes[eye * kEye * kRows + x];
            if ((x & 1) == eye) black = std::max(black, pixel.r);
            else white = std::min(white, pixel.r);
        }
    }
    std::printf("1:1 HDR stripes: darkest white %d, brightest black %d\n", white, black);
    Check(black == 0 && white >= 253, "exact texels in both eyes without filtering or a round trip through UV");

    eyes = Eyes(gpu, picture.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, kEye / 2);
    Check(std::ranges::all_of(eyes, [](Pixel p) { return std::abs(p.r - 188) <= 2; }),
          "at half width black and white still average in linear light");

    picture = Source(gpu, {23, 45, 99}, {201, 180, 95}, false, DXGI_FORMAT_R8G8B8A8_TYPELESS);
    eyes = Eyes(gpu, picture.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    Check(Whole(eyes, 0, {23, 45, 99}, 2) && Whole(eyes, 1, {201, 180, 95}, 2),
          "the 1:1 path decodes hardware sRGB exactly once");
    PreserveDetailGamut(gpu);
    PreserveDetailColor(gpu);
    std::printf("%u pictures without a border: %016llx\n", g_pictures, static_cast<unsigned long long>(g_all));
    Border(gpu);
}
