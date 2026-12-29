// The larger image with the dense middle of each eye, on software D3D12: grey eyes, and middles with bars that only the second DLSS saw.
#include "render/dense_eyes.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

#include "region_bench.h"
#include "render/frame_warp.h"
#include "render/gpu_work.h"
#include "render/middle_ways.h"

namespace {

using bench::Check;
using bench::Must;
using bench::Pixel;
constexpr UINT kDrawnWidth = 160, kDrawnHeight = 96, kWidth = 240, kHeight = 144;       // one eye, as drawn and as shown
constexpr UINT kMiddleWidth = 80, kMiddleHeight = 48;                                   // as drawn: 160 x 96 when dense, 120 x 72 of the eye
constexpr std::array<UINT, 2> kLeft{48, 32}, kTop{24, 24};                              // of the middle in each eye, as drawn
constexpr float kDensity = render::DenseEyes::kDensity;
constexpr auto kOutput = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr float kGrey = .2f;
const float kLit = kGrey * std::pow(1.5f, 1.3f);  // a bar half as bright again, as strong as the eye gets it

using Light = std::function<float(int eye, int x, int y)>;

bench::ComPtr<ID3D12Resource> Lit(bench::Gpu& gpu, UINT width, UINT height, const std::function<float(int, int)>& light) {
    std::vector<Pixel> pixels(width * height);
    for (UINT i = 0; i < pixels.size(); ++i) {
        const float value = light(static_cast<int>(i % width), static_cast<int>(i / width));
        DirectX::PackedVector::XMFLOAT3PK packed(value, value, value);
        std::memcpy(&pixels[i], &packed, 4);
    }
    const auto from = gpu.Picture(DXGI_FORMAT_R11G11B10_FLOAT, width, pixels, D3D12_RESOURCE_STATE_COPY_SOURCE);
    auto made = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, width, height, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    gpu.list->CopyResource(made.Get(), from.Get());
    gpu.Barrier(made.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kOutput);
    gpu.Finish();
    return made;
}

// `aside`: how much farther to the left the game's blocks put the middle, in pixels as drawn.
render::PairMiddle Keep(bench::Gpu& gpu, const Light& dense, UINT width = 2 * kMiddleWidth, UINT height = 2 * kMiddleHeight, UINT aside = 0) {
    const auto picture = Lit(gpu, 2 * kWidth, kHeight, [](int, int) { return kGrey; });
    std::array<bench::ComPtr<ID3D12Resource>, 2> middles;
    std::array<render::MiddleOutput, 2> eyes{};
    for (UINT eye = 0; eye < 2; ++eye) {
        middles[eye] = Lit(gpu, width, height, [&](int x, int y) { return dense(static_cast<int>(eye), x, y); });
        eyes[eye] = {middles[eye].Get(), {eye * kDrawnWidth + kLeft[eye] - aside, kTop[eye], kMiddleWidth, kMiddleHeight},
                     {eye * kDrawnWidth, 0, kDrawnWidth, kDrawnHeight}, eye * kWidth, kWidth, kHeight};
    }
    render::PairMiddle kept;
    std::vector<bench::ComPtr<ID3D12Resource>> replaced;
    std::string why;
    bench::BarrierSpy spy(gpu);
    Must(render::KeepMiddle(gpu.list.Get(), picture.Get(), kOutput, eyes, kept, replaced, why), "the middles are kept");
    D3D12_RESOURCE_STATES left{};
    Must(spy.Follows(picture.Get(), kOutput, left) && left == kOutput && spy.Follows(middles[1].Get(), kOutput, left) && left == kOutput, "everything returns to its state");
    gpu.Finish();
    return kept;
}

// `bar`: a brighter one from there on in both eyes, `border` pixels around each eye's own picture.
std::unique_ptr<render::DenseEyes> Make(bench::Gpu& gpu, UINT border = 0, LONG bar = -1) {
    std::string error;
    auto dense = render::DenseEyes::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, border, border, error);
    Must(dense != nullptr, "the larger image is made");
    // Both eyes grey, as the game's curve would show that light.
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    bench::ComPtr<ID3D12DescriptorHeap> targets;
    gpu.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets));
    D3D12_RENDER_TARGET_VIEW_DESC view{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_RTV_DIMENSION_TEXTURE2DARRAY};
    view.Texture2DArray.ArraySize = 2;
    const auto at = targets->GetCPUDescriptorHandleForHeapStart();
    gpu.device->CreateRenderTargetView(dense->inner(), &view, at);
    constexpr float grey[4]{kGrey, kGrey, kGrey, 1};
    gpu.list->ClearRenderTargetView(at, grey, 0, nullptr);
    constexpr float brighter[4]{2 * kGrey, 2 * kGrey, 2 * kGrey, 1};
    const D3D12_RECT rect{bar, 0, bar + 8, kHeight};
    if (bar >= 0) gpu.list->ClearRenderTargetView(at, brighter, 1, &rect);
    gpu.Finish();
    return dense;
}

constexpr UINT kImageWidth = static_cast<UINT>(kWidth * kDensity), kImageHeight = static_cast<UINT>(kHeight * kDensity);
using Eyes = std::array<std::vector<Pixel>, 2>;

Eyes Finish(bench::Gpu& gpu, render::DenseEyes& dense, const render::MiddleDetail* detail, const render::EyeWindows& window = render::kAllOfIt) {
    constexpr auto target = D3D12_RESOURCE_STATE_RENDER_TARGET;
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kImageWidth, kImageHeight, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0},
                                   D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    const auto image = gpu.Make(desc, D3D12_HEAP_TYPE_DEFAULT, target);
    std::string error;
    Must(dense.Finish(gpu.list.Get(), image.Get(), detail, {}, error, window), "the larger image is drawn");
    gpu.Barrier(image.Get(), target, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Eyes seen;
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto one = gpu.Texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kImageWidth, kImageHeight, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_TEXTURE_COPY_LOCATION from{image.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {.SubresourceIndex = eye}},
                                          to{one.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        seen[eye] = gpu.Read(one.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    }
    return seen;
}

float LightAt(const std::vector<Pixel>& image, float x, float y) {
    const auto pixel = image[static_cast<std::size_t>(y) * kImageWidth + static_cast<std::size_t>(x)];
    const float v = static_cast<float>(bench::Channel(pixel, 0)) / 255;
    return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
}
// Where a pixel of the dense middle is in the image.
std::array<float, 2> Place(int eye, float x, float y) {
    const auto i = static_cast<std::size_t>(eye);
    constexpr float grown = static_cast<float>(kImageWidth) / kDrawnWidth;
    return {(static_cast<float>(kLeft[i]) + x / 2) * grown, (static_cast<float>(kTop[i]) + y / 2) * grown};
}
float Spread(const std::vector<Pixel>& image) {
    float least = 1, most = 0;
    for (const auto pixel : image) least = std::min(least, static_cast<float>(bench::Channel(pixel, 0)) / 255), most = std::max(most, static_cast<float>(bench::Channel(pixel, 0)) / 255);
    return most - least;
}

// A bar twelve pixels wide of the dense picture, half as bright again.
constexpr int kBar = 12;
float Bar(int from, int x) { return x >= from && x < from + kBar ? 1.5f * kGrey : kGrey; }
constexpr std::array<int, 2> kFrom{64, 84};

void WhatTheMiddleSawIsInItsPlace(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    Check(Spread(Finish(gpu, *dense, nullptr)[0]) < .001f, "without a middle the larger image is the picture");
    const auto kept = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    const auto* detail = dense->Of(gpu.list.Get(), kept, 7, 0);
    Must(detail != nullptr, "the detail of a pair");
    const auto seen = Finish(gpu, *dense, detail);
    for (int eye = 0; eye < 2; ++eye) {
        const auto& image = seen[static_cast<std::size_t>(eye)];
        const auto from = static_cast<float>(kFrom[static_cast<std::size_t>(eye)]);
        const auto light = [&](float x) { const auto at = Place(eye, x, kMiddleHeight); return LightAt(image, at[0], at[1]); };
        std::printf("eye %d: %.3f before the bar, %.3f in it, %.3f after it\n", eye, light(from - 6), light(from + kBar / 2.f), light(from + kBar + 6));
        Check(std::abs(light(from + kBar / 2.f) - kLit) < .02f, "the bar is there, 1.3 times as strong as the dense picture has it");
        Check(std::abs(light(from - 6) - kGrey) < .012f && std::abs(light(from + kBar + 6) - kGrey) < .012f, "beside it the picture is as it was");
        Check(light(from - 1.5f) < 1.25f * kGrey && light(from + 1.5f) > 1.3f * kGrey, "its edge stands where the middle has it");
    }
    Check(dense->Of(gpu.list.Get(), kept, 7, 0) == detail, "the same pair is not made twice");
}

// Of a picture that shows more than the eye is to see, the image holds the eye's part alone, and the detail stays on what it belongs to.
void AWindowShowsItsPartOfThePicture(bench::Gpu& gpu) {
    constexpr render::EyeWindows windows{{{0, 0, .8f, 1}, {.2f, 0, .8f, 1}}};
    constexpr UINT kAround = 16;
    constexpr LONG kStrip = 120;
    const auto image = Finish(gpu, *Make(gpu, kAround, kStrip), nullptr, windows);
    const auto dense = Make(gpu);
    const auto kept = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    const auto seen = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 7, 0), windows);
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const float left = windows[eye][0], across = windows[eye][2], own = kWidth - 2.f * kAround;
        const auto strip = [&](float x) { return LightAt(image[eye], (kAround + (x - kAround - left * own) / across) * kDensity, kImageHeight / 2.f); };
        std::printf("eye %zu: %.3f before the strip, %.3f in it, %.3f after it\n", eye, strip(kStrip - 3), strip(kStrip + 4), strip(kStrip + 11));
        Check(std::abs(strip(kStrip + 4) - 2 * kGrey) < .02f && std::abs(strip(kStrip - 3) - kGrey) < .012f && std::abs(strip(kStrip + 11) - kGrey) < .012f, "the window is enlarged to the whole image, and the border lies around it");
        const auto light = [&](float x) { return LightAt(seen[eye], (Place(static_cast<int>(eye), x, 0)[0] / kImageWidth - left) / across * kImageWidth, kImageHeight / 2.f); };
        const auto from = static_cast<float>(kFrom[eye]);
        Check(std::abs(light(from + kBar / 2.f) - kLit) < .02f && std::abs(light(from - 6) - kGrey) < .012f && std::abs(light(from + kBar + 6) - kGrey) < .012f, "and the detail goes with it");
    }
}

// A window that ends less than a pixel beside the middle is moved to it: each pixel of the middle is then one of the image, and none is read between two.
void AWindowGoesToThePixelsOfTheMiddle(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    const auto kept = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    const auto* detail = dense->Of(gpu.list.Get(), kept, 7, 0);
    Must(detail != nullptr, "the detail of a pair");
    const auto with = [&](float pixels) {
        auto windows = detail->place;
        for (auto& one : windows) one[0] += pixels * one[2] / kImageWidth, one[1] -= pixels * one[3] / kImageHeight;
        return Finish(gpu, *dense, detail, windows);
    };
    const auto exact = with(0), beside = with(.8f), away = with(2.5f);
    for (std::size_t eye = 0; eye < 2; ++eye) {
        Check(beside[eye] == exact[eye], "less than a pixel beside it is on it");
        Check(away[eye] != exact[eye], "further away stays where it is");
    }
    // One way may fit while the other does not, and the end counts as much as the beginning.
    constexpr std::array<float, 4> place{.15f, 0, .85f, 1};
    const auto one = render::Aligned({.1502f, 0, .8498f, .9f}, place, 2688, 3024);
    Check(one[0] == place[0] && one[2] == place[2] && one[1] == 0 && one[3] == .9f, "each way by itself");
    Check(render::Aligned({.15f, 0, .8494f, 1}, place, 2688, 3024)[2] == .8494f, "a window that ends two pixels sooner is another one");
}

// Above a quality of 75% DLSS makes the middle less than twice as large as it was drawn, and not by quite the same each way.
void AMiddleThatGrewLessIsInItsPlaceToo(bench::Gpu& gpu) {
    constexpr UINT kFullWidth = 128, kFullHeight = 72;
    constexpr float across = 2.f * kMiddleWidth / kFullWidth, down = 2.f * kMiddleHeight / kFullHeight;
    const auto dense = Make(gpu);
    constexpr std::array<int, 2> from{50, 66};
    constexpr int kTopOfIt = 30;
    const auto kept = Keep(gpu, [&](int eye, int x, int y) { return y >= kTopOfIt ? Bar(from[static_cast<std::size_t>(eye)], x) : kGrey; }, kFullWidth, kFullHeight);
    Check(kept.width == kFullWidth && kept.height == kFullHeight, "kept as large as it was made");
    const auto seen = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0));
    for (int eye = 0; eye < 2; ++eye) {
        const auto start = static_cast<float>(from[static_cast<std::size_t>(eye)]);
        const auto light = [&](float x, float y) {
            const auto at = Place(eye, x * across, y * down);
            return LightAt(seen[static_cast<std::size_t>(eye)], at[0], at[1]);
        };
        const float in = light(start + kBar / 2.f, 40), above = light(start + kBar / 2.f, 24);
        std::printf("eye %d, less grown: %.3f in the bar, %.3f above it\n", eye, in, above);
        Check(std::abs(in - kLit) < .02f && std::abs(above - kGrey) < .012f, "the bar is there");
        Check(std::abs(light(start - 6, 40) - kGrey) < .012f && std::abs(light(start + kBar + 6, 40) - kGrey) < .012f, "and only there");
        Check(light(start - 1.5f, 40) < 1.25f * kGrey && light(start + 1.5f, 40) > 1.3f * kGrey, "its edge stands where the middle has it");
    }
}

// The mod's own magazines lie before what the game drew. Their alpha is 0.
void WhatTheModDrewStaysBare(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    constexpr int kUpper = kHeight / 2;
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    bench::ComPtr<ID3D12DescriptorHeap> targets;
    gpu.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets));
    D3D12_RENDER_TARGET_VIEW_DESC view{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_RTV_DIMENSION_TEXTURE2DARRAY};
    view.Texture2DArray.ArraySize = 2;
    const auto at = targets->GetCPUDescriptorHandleForHeapStart();
    gpu.device->CreateRenderTargetView(dense->inner(), &view, at);
    constexpr float bare[4]{kGrey, kGrey, kGrey, 0};
    const D3D12_RECT upper{0, 0, kWidth, kUpper};
    gpu.list->ClearRenderTargetView(at, bare, 1, &upper);
    gpu.Finish();
    const auto kept = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    const auto image = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0))[0];
    const auto light = [&](float y) { const auto place = Place(0, static_cast<float>(kFrom[0]) + kBar / 2.f, y); return LightAt(image, place[0], place[1]); };
    std::printf("in the bar: %.3f where the mod drew, %.3f beside it\n", light(kMiddleHeight - 12), light(kMiddleHeight + 12));
    Check(std::abs(light(kMiddleHeight - 12) - kGrey) < .002f, "no detail of what lies behind comes over what the mod drew");
    Check(std::abs(light(kMiddleHeight + 12) - kLit) < .02f, "beside it the bar is there");
    Check(std::ranges::all_of(image, [](Pixel p) { return p >> 24 == 255; }), "the image for the headset is solid");
}

// DLSS may refuse the middle, for want of memory. Nothing was written then, and the picture stays as it was.
void NothingComesOfAMiddleThatDlssNeverMade(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    const auto kept = Keep(gpu, [](int, int, int) { return 0.f; });
    Check(Spread(Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0))[0]) < .001f, "an empty middle changes nothing");
}

void TheGridOfDlssIsTakenOut(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    const auto kept = Keep(gpu, [](int, int x, int y) { return kGrey * (1 + ((x & 1) ? .06f : -.06f) + ((y & 1) ? .06f : -.06f)); });
    const auto* detail = dense->Of(gpu.list.Get(), kept, 1, 0);
    const float spread = Spread(Finish(gpu, *dense, detail)[0]);
    std::printf("a grid of 24%% leaves %.4f of the range\n", spread);
    Check(spread < .02f, "a grid from pixel to pixel does not reach the eye");
}

void NoBorderOfTheMiddleShows(bench::Gpu& gpu) {
    const auto dense = Make(gpu);
    const auto kept = Keep(gpu, [](int, int, int) { return 1.2f * kGrey; });  // as if both had another brightness
    const auto image = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0))[1];
    float most = 0;
    for (UINT x = 1; x < kImageWidth; ++x) {
        const float y = static_cast<float>(kImageHeight) / 2;
        most = std::max(most, std::abs(LightAt(image, static_cast<float>(x), y) - LightAt(image, static_cast<float>(x - 1), y)));
    }
    std::printf("largest step across the border %.4f\n", most);
    Check(most < .008f, "the middle fades out toward its border");
}

// The whole wall goes to the right between two pairs, and the bar with it. Where the game draws another share of its picture, the middle
// of the pair before is a block farther to the left.
// `beside`: made on a compute queue, and seen by the list that draws the image.
void TheDetailGoesAlongWithTheMadePicture(bench::Gpu& gpu, int aside, bool beside) {
    constexpr int kCame = 24;  // pixels of the dense picture, 12 as drawn
    const auto dense = Make(gpu);
    const auto before = Keep(gpu, [&](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)] - kCame + 2 * aside, x); },
                             2 * kMiddleWidth, 2 * kMiddleHeight, static_cast<UINT>(aside));
    const auto newest = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    std::vector<Pixel> grey(2 * kWidth * kHeight, bench::Bytes(124, 124, 124, 255)), depth(2 * kDrawnWidth * kDrawnHeight), motion(depth.size());
    for (std::size_t i = 0; i < depth.size(); ++i) {
        const float near_over = .1f / 4;
        std::memcpy(&depth[i], &near_over, 4);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-kCame / 2.f / kDrawnWidth / (i / kDrawnWidth % 2 ? -1.f : -.5f));
    }
    const render::PairMotion moved{gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWidth, depth, D3D12_RESOURCE_STATE_COMMON),
                                   gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWidth, motion, D3D12_RESOURCE_STATE_COMMON), kDrawnWidth, kDrawnHeight};
    const auto a = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kWidth, grey, D3D12_RESOURCE_STATE_COPY_DEST),
               b = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kWidth, grey, D3D12_RESOURCE_STATE_COPY_DEST);
    constexpr std::array<float, 4> span{-1, 1, -.6f, .6f};
    const render::WarpEye eye{span, span, .1f, span, span, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}};
    std::string error;
    const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_COMPUTE};
    bench::ComPtr<ID3D12CommandQueue> queue = gpu.queue;
    if (beside) Must(SUCCEEDED(gpu.device->CreateCommandQueue(&desc, IID_PPV_ARGS(queue.ReleaseAndGetAddressOf()))), "a compute queue");
    dense->Beside(beside);
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kWidth, kHeight, error);
    const render::MiddleDetail* made = nullptr;
    const auto record = [&](ID3D12GraphicsCommandList* list) {
        Must(warp && warp->RecordMotion(list, moved, {eye, eye}, nullptr, nullptr, error) &&
                 warp->RecordMotion(list, moved, {eye, eye}, a.Get(), b.Get(), error), "the motion of two pairs");
        const auto* first = dense->Of(list, before, 1, 2);
        const auto* second = dense->Of(list, newest, 2, 1);
        Must(first && second && first != second, "the detail of both pairs");
        made = dense->Between(*first, *second);
        Must(made != nullptr, "room between them");
        const render::FrameWarp::Middles middles{*first, *second, *made};
        Must(warp->RecordPicture(list, a.Get(), b.Get(), .5f, error, &middles), "a picture between them");
    };
    if (!beside) record(gpu.list.Get());
    if (beside) {
        bench::BarrierSpy spy(gpu, desc.Type);
        Must(render::GpuWork::Create(gpu.device.Get(), queue.Get(), error)->Run(record, error), "the compute queue takes the list");
        Check(spy.FitCompute(), "every texture is in a state that a compute list may name");
    }
    const auto seen = Finish(gpu, *dense, made);
    for (int i = 0; i < 2; ++i) {
        const auto light = [&](float x) { const auto at = Place(i, x, kMiddleHeight); return LightAt(seen[static_cast<std::size_t>(i)], at[0], at[1]); };
        const auto half = static_cast<float>(kFrom[static_cast<std::size_t>(i)] - kCame / 2);
        std::printf("eye %d: %.3f where it was, %.3f half way, %.3f where it is\n", i, light(half - 9), light(half + kBar / 2.f), light(half + kBar + 9));
        Check(std::abs(light(half + kBar / 2.f) - kLit) < .03f, "half way in time the bar is half way");
        Check(light(half - 9) < 1.06f * kGrey && light(half + kBar + 9) < 1.06f * kGrey, "and nowhere else");
    }
}

// The compute passes that the card is asked for, and the one of them that it refuses. There is one at a time.
class ComputePasses {
public:
    explicit ComputePasses(bench::Gpu& gpu) : at_(*reinterpret_cast<void***>(gpu.device.Get()) + 11) {  // CreateComputePipelineState
        real_ = reinterpret_cast<decltype(&Make)>(*at_), active_ = this;
        Write(reinterpret_cast<void*>(&Make));
    }
    ~ComputePasses() { Write(reinterpret_cast<void*>(real_)), active_ = nullptr; }
    ComputePasses(const ComputePasses&) = delete;
    ComputePasses& operator=(const ComputePasses&) = delete;
    unsigned asked = 0, refused = 0;  // refused: which of them, counted from 1

private:
    static HRESULT STDMETHODCALLTYPE Make(ID3D12Device* device, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID kind, void** out) {
        return ++active_->asked == active_->refused ? E_OUTOFMEMORY : active_->real_(device, desc, kind, out);
    }
    void Write(void* method) {
        DWORD was = 0;
        Must(VirtualProtect(at_, sizeof(void*), PAGE_READWRITE, &was), "the table can be written");
        *at_ = method;
    }
    inline static ComputePasses* active_ = nullptr;
    void** at_;
    decltype(&Make) real_;
};

// A card that refuses a pass of the compute queue leaves the middle as it was, whole. Until that queue is asked for, nothing of it is made.
void AMiddleOutlivesARefusedQueue(bench::Gpu& gpu) {
    const auto kept = Keep(gpu, [](int eye, int x, int) { return Bar(kFrom[static_cast<std::size_t>(eye)], x); });
    for (const unsigned refused : {1u, 2u}) {
        ComputePasses passes(gpu);
        const auto dense = Make(gpu);
        const auto* detail = dense->Of(gpu.list.Get(), kept, 7, 0);
        Must(detail != nullptr, "the detail of a pair");
        const auto textures = detail->eyes;
        const auto before = Finish(gpu, *dense, detail);
        Check(passes.asked == 0, "no compute pass is made for the drawing queue");
        passes.refused = refused;
        Check(!dense->Beside(true) && passes.asked == refused, "it says that the card refused one");
        Check(dense->Of(gpu.list.Get(), kept, 7, 0) == detail && detail->eyes == textures, "the detail is still the one that was made");
        bench::BarrierSpy spy(gpu);
        const auto* next = dense->Of(gpu.list.Get(), kept, 8, 7);
        Must(next != nullptr && next != detail, "the detail of the next pair");
        D3D12_RESOURCE_STATES left{};
        constexpr auto read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        Check(spy.Count(next->eyes[0]) == 2 && spy.Follows(next->eyes[0], read, left) && left == read, "it is drawn as before, in the states of that queue");
        Check(Finish(gpu, *dense, next) == before, "and looks the same to the last bit");
        const auto so_far = passes.asked;
        Check(dense->Beside(false) && passes.asked == so_far, "off was never left");
        Check(dense->Beside(true) && dense->Beside(false) && dense->Beside(true) && passes.asked == so_far + 3 - refused, "a card that gives them gives each once");
    }
}

// A middle that nearly has the image's own pixels is moved onto them, by less than one, and read as it is.
void AMiddleStandsOnWholePixels() {
    const std::array<float, 4> place{470.3f / 2688, 660.8f / 3024, 1471.6f / 2688, 1360.4f / 3024};
    const auto on = render::OnWholePixels(place, {1472, 1360}, {2688, 3024}, {672, 189}).value();
    for (std::size_t way = 0; way < 2; ++way) {
        const float pixels = way ? 3024.f : 2688.f, start = on[way] * pixels;
        Check(std::abs(start - std::round(start)) < .001f && std::abs(start - place[way] * pixels) < .8f && std::abs(on[way + 2] * pixels - (way ? 1360 : 1472)) < .001f, "whole pixels, next to where it was");
    }
    const auto half = render::OnWholePixels(place, {1472, 1360}, {2688, 3024}, {672.8f, 189}).value();
    Check(std::abs(half[0] * 2688 + .8f - std::round(half[0] * 2688 + .8f)) < .001f, "of the image, whose border may be a part of a pixel off");
    Check(!render::OnWholePixels(place, {1472, 1360}, {2688, 3024}, {672.4f, 189}), "one that lies between two stays there");
    Check(!render::OnWholePixels(place, {1376, 1360}, {2688, 3024}, {672, 189}), "one that is less dense stays where it was");
    const std::array<float, 4> large{.0101f, .0102f, 2600.2f / 2688, 2900.3f / 3024};
    Check(!render::OnWholePixels(large, {2600, 2900}, {2688, 3024}, {672, 189}), "and so does a whole eye");
    Check(render::PixelForPixel(on, {1472, 1360}, {2688, 3024}, {672, 189}) && !render::PixelForPixel(place, {1472, 1360}, {2688, 3024}, {672, 189}), "each pixel is one of the image after the move, not before");
    Check(render::PixelForPixel({0, 0, 1, 1}, {2688, 3024}, {2688, 3024}, {672, 189}) && !render::PixelForPixel({0, 0, 1, 1}, {2304, 2592}, {2688, 3024}, {672, 189}) &&
              !render::PixelForPixel({0, 0, 1, 1}, {2688, 3024}, {2688, 3024}, {672.5f, 189}), "a whole eye as large as the image has it so too, unless the border ends within a pixel");
}

// A middle as dense as the image, whose place lies a quarter of a pixel aside of the image's: thin lines come out stronger once it stands on them, in the eye asked for alone.
void ThinLinesAreNotReadBetweenPixels(bench::Gpu& gpu) {
    Eyes seen;
    UINT width = 180, height = 108;  // of the middle: as many as the image has there
    const auto strength = [&](double on, double only, double as = 0, bool heard = true) {
        const std::atomic<double> on_pixels = on, eyes = only, laid = as;
        if (heard) render::MiddleWays::on_pixels = &on_pixels, render::MiddleWays::eyes = &eyes, render::MiddleWays::strength = &laid;
        const auto dense = Make(gpu);
        const auto kept = Keep(gpu, [](int, int x, int) { return kGrey * (1 + .2f * std::sin(6.2831853f * static_cast<float>(x) / 2.7f)); }, width, height, 3);
        seen = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0));
        render::MiddleWays::on_pixels = render::MiddleWays::eyes = render::MiddleWays::strength = nullptr;
        std::array<float, 2> found{};
        for (std::size_t eye = 0; eye < 2; ++eye) {
            float sum = 0, square = 0;
            const float from = static_cast<float>(kLeft[eye] - 3) * 2.25f + 40, across = 100;
            for (float x = from; x < from + across; ++x) { const float light = LightAt(seen[eye], x, kImageHeight / 2.f); sum += light, square += light * light; }
            found[eye] = std::sqrt(square / across - sum * sum / across / across);
        }
        return found;
    };
    strength(0, 0, 0, false);
    auto before = seen;
    const auto off = strength(0, 0);
    Check(seen == before, "switched off, the picture is the same to the last bit");
    const auto placed = strength(1, 0, 1.3), both = strength(1, 0), left = strength(1, 1);
    std::printf("thin lines a quarter of a pixel aside: %.4f, on the image's pixels %.4f, and as strong as they are laid there %.4f\n", off[0], placed[0], both[0]);
    Check(placed[0] > 1.03f * off[0] && placed[1] > 1.03f * off[1], "nothing is lost between two pixels");
    strength(1, 0), before = seen, strength(1, 0, 1.2);
    Check(seen == before && both[0] < placed[0] && both[0] > off[0], "there it is laid on a little less, and still shows more");
    Check(left[0] == both[0] && left[1] == off[1], "a trial can have it in one eye");
    // `picture.lean`: read as it stands, not as a filter that finds the same.
    const std::atomic<double> lean = 1;
    const auto apart = [&](double on) {
        render::MiddleWays::lean = nullptr, strength(on, 0);
        const auto plain = seen;
        render::MiddleWays::lean = &lean, strength(on, 0);
        render::MiddleWays::lean = nullptr;
        int most = 0;
        for (std::size_t eye = 0; eye < 2; ++eye)
            for (std::size_t i = 0; i < plain[eye].size(); ++i) most = std::max(most, std::abs(static_cast<int>(bench::Channel(plain[eye][i], 0)) - static_cast<int>(bench::Channel(seen[eye][i], 0))));
        return most;
    };
    const int same = apart(1), beside = apart(0);
    std::printf("with fewer reads at most %d of 255 off, and %d where it lies between two pixels\n", same, beside);
    Check(same <= 1 && beside == 0, "the same picture with fewer reads, and a middle between two pixels is read as before");
    width = 160, height = 96;
    strength(0, 0), before = seen, strength(1, 0);
    Check(seen == before, "one with fewer pixels than the image, and so the larger eyes, stays as it was to the last bit");
}

// The marks of leaves and grass (MarkPlants) take the detail off where they stand, in the eye that has them, on both ways to make it.
void PlantsLoseTheirDetailInTheMiddle(bench::Gpu& gpu) {
    auto kept = Keep(gpu, [](int, int, int) { return 1.5f * kGrey; });
    // Of both eyes side by side: the lower half of the right eye's.
    std::vector<Pixel> marks(16 * 8, bench::Bytes(0, 0, 0, 255));
    for (std::size_t i = 0; i < marks.size(); ++i) if (i / 16 >= 4 && i % 16 >= 8) marks[i] = bench::Bytes(255, 255, 255, 255);
    kept.plants = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 16, marks, D3D12_RESOURCE_STATE_COMMON);
    kept.plants_at = {{{0, 0, .5f, 1}, {.5f, 0, .5f, 1}}};
    const auto light = [&](float less) {
        kept.less = {less, less};
        const auto dense = Make(gpu);
        const auto seen = Finish(gpu, *dense, dense->Of(gpu.list.Get(), kept, 1, 0));
        std::array<std::array<float, 2>, 2> found{};
        for (int eye = 0; eye < 2; ++eye)
            for (int low = 0; low < 2; ++low) {
                const auto at = Place(eye, kMiddleWidth, kMiddleHeight * (low ? 1.5f : .5f));
                found[static_cast<std::size_t>(eye)][static_cast<std::size_t>(low)] = LightAt(seen[static_cast<std::size_t>(eye)], at[0], at[1]);
            }
        return found;
    };
    const auto before = light(0), after = light(1);
    std::printf("left eye %.3f and %.3f, right eye %.3f and %.3f, was %.3f\n", after[0][0], after[0][1], after[1][0], after[1][1], before[1][1]);
    Check(before[1][1] > 1.3f * kGrey && after[0] == before[0] && after[1][0] == before[1][0], "what is no plant keeps its detail");
    Check(std::abs(after[1][1] - kGrey) < .01f, "a plant looks as it does in the eye's own picture");
}

}  // namespace

int main() {
    bench::Gpu gpu;
    WhatTheMiddleSawIsInItsPlace(gpu);
    AWindowShowsItsPartOfThePicture(gpu);
    AWindowGoesToThePixelsOfTheMiddle(gpu);
    AMiddleThatGrewLessIsInItsPlaceToo(gpu);
    WhatTheModDrewStaysBare(gpu);
    NothingComesOfAMiddleThatDlssNeverMade(gpu);
    TheGridOfDlssIsTakenOut(gpu);
    NoBorderOfTheMiddleShows(gpu);
    for (const bool beside : {false, true})
        for (const int aside : {0, 8}) TheDetailGoesAlongWithTheMadePicture(gpu, aside, beside);
    AMiddleOutlivesARefusedQueue(gpu);
    AMiddleStandsOnWholePixels();
    ThinLinesAreNotReadBetweenPixels(gpu);
    PlantsLoseTheirDetailInTheMiddle(gpu);
}
