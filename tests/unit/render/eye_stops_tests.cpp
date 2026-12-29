// What a larger DLSS of the drawn eyes saw beyond the game's picture, on software D3D12: of a whole eye and of its middle, of one eye alone and
// of both, down to the larger image that the headset gets.
#include "render/eye_stops.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <set>
#include <string>

#include "region_bench.h"
#include "render/dense_eyes.h"
#include "render/middle_ways.h"

namespace {

using bench::Check;
using bench::Must;
using bench::Pixel;
constexpr UINT kWidth = 256, kHeight = 192;  // of an eye as shown
constexpr auto kOutput = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr float kGrey = .2f;

using Light = std::function<float(int, int)>;

bench::ComPtr<ID3D12Resource> Lit(bench::Gpu& gpu, UINT width, UINT height, const Light& light) {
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

// A size at which the game draws an eye, and the part of it that DLSS makes larger: all of it, or its middle.
struct Kind {
    const char* name;
    UINT drawn_width, drawn_height;
    render::MiddlePlace part;
    UINT width, height;  // as DLSS makes it
    bool whole() const { return part.width == drawn_width; }
};
constexpr std::array kKinds{Kind{"the whole eye, 80 % drawn", 208, 152, {0, 0, 208, 152}, 384, 288}, Kind{"the whole eye, all drawn", 256, 192, {0, 0, 256, 192}, 384, 288},
                            Kind{"its middle, 80 % drawn", 208, 152, {48, 40, 112, 72}, 208, 136}, Kind{"its middle, all drawn", 256, 192, {56, 56, 144, 88}, 208, 136}};

struct Kept {
    render::PairMiddle middle;
    std::vector<bench::ComPtr<ID3D12Resource>> replaced;
};
// `eyes`: which were drawn. One alone stands in the left half of the picture. `dense`: the light in what DLSS made of an eye.
void Keep(bench::Gpu& gpu, const Kind& kind, std::array<bool, 2> eyes, const std::function<float(int eye, int x, int y)>& dense, Kept& kept, float beside = 4,
          const render::PairMotion* motion = nullptr, const std::array<render::Stand, 2>& stands = {}) {
    const bool single = eyes[0] != eyes[1];
    // Beside a single eye lies nothing of use: it must not be seen at the border.
    const auto picture = Lit(gpu, 2 * kWidth, kHeight, [&](int x, int) { return single && x >= static_cast<int>(kWidth) ? beside : kGrey; });
    std::array<bench::ComPtr<ID3D12Resource>, 2> larger;
    std::array<render::MiddleOutput, 2> outputs{};
    for (UINT eye = 0; eye < 2; ++eye) {
        if (!eyes[eye]) continue;
        const UINT tile = single ? 0 : eye;
        larger[eye] = Lit(gpu, kind.width, kind.height, [&](int x, int y) { return dense(static_cast<int>(eye), x, y); });
        auto part = kind.part;
        part.left += tile * kind.drawn_width;
        outputs[eye] = {larger[eye].Get(), part, {tile * kind.drawn_width, 0, kind.drawn_width, kind.drawn_height}, tile * kWidth, kWidth, kHeight};
    }
    std::string why;
    bench::BarrierSpy spy(gpu);
    if (motion) render::MarkPlants(gpu.list.Get(), picture.Get(), *motion, stands, outputs, kept.middle, kept.replaced);
    if (!render::KeepStops(gpu.list.Get(), picture.Get(), kOutput, outputs, kept.middle, kept.replaced, why)) Must(false, why.c_str());
    for (auto* image : {picture.Get(), larger[eyes[0] ? 0 : 1].Get()}) {
        D3D12_RESOURCE_STATES left{};
        Must(spy.Follows(image, kOutput, left) && left == kOutput, "everything returns to its state");
    }
    gpu.Finish();
}

// The bytes of a texture that has one a pixel.
std::vector<std::uint8_t> Raw(bench::Gpu& gpu, ID3D12Resource* texture) {
    const auto desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 total = 0;
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
    const auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    to.PlacedFootprint = layout;
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Finish();
    const std::uint8_t* bytes = nullptr;
    Must(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<std::uint8_t**>(&bytes)))), "the bytes are read");
    std::vector<std::uint8_t> out(static_cast<std::size_t>(desc.Width) * desc.Height);
    for (UINT y = 0; y < desc.Height; ++y) std::memcpy(&out[y * desc.Width], bytes + layout.Offset + y * layout.Footprint.RowPitch, desc.Width);
    readback->Unmap(0, nullptr);
    return out;
}

// In stops.
std::vector<float> Stops(bench::Gpu& gpu, ID3D12Resource* texture) {
    const auto desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 total = 0;
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
    const auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    to.PlacedFootprint = layout;
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Finish();
    const std::int8_t* bytes = nullptr;
    Must(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<std::int8_t**>(&bytes)))), "the stops are read");
    std::vector<float> out(static_cast<std::size_t>(desc.Width) * desc.Height);
    for (UINT y = 0; y < desc.Height; ++y)
        for (UINT x = 0; x < desc.Width; ++x) out[y * desc.Width + x] = std::max(-1.f, static_cast<float>(bytes[layout.Offset + y * layout.Footprint.RowPitch + x]) / 127) * render::kMostStops;
    readback->Unmap(0, nullptr);
    return out;
}

// `picture.lean` for as long as it stands.
class Lean {
public:
    explicit Lean(double on) : on_(on) { render::MiddleWays::lean = &on_; }
    ~Lean() { render::MiddleWays::lean = nullptr; }
    Lean(const Lean&) = delete;
    Lean& operator=(const Lean&) = delete;

private:
    const std::atomic<double> on_;
};

// Which passes a list was given.
class PassSpy {
public:
    explicit PassSpy(bench::Gpu& gpu) : at_(*reinterpret_cast<void***>(gpu.list.Get()) + 25) {  // SetPipelineState
        real_ = reinterpret_cast<decltype(&Set)>(*at_), active_ = this;
        Write(reinterpret_cast<void*>(&Set));
    }
    ~PassSpy() { Write(reinterpret_cast<void*>(real_)), active_ = nullptr; }
    PassSpy(const PassSpy&) = delete;
    PassSpy& operator=(const PassSpy&) = delete;
    std::set<ID3D12PipelineState*> seen;

private:
    static void STDMETHODCALLTYPE Set(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pass) { active_->seen.insert(pass), active_->real_(list, pass); }
    void Write(void* method) {
        DWORD was = 0;
        Must(VirtualProtect(at_, sizeof(void*), PAGE_READWRITE, &was), "the table can be written");
        *at_ = method;
    }
    inline static PassSpy* active_ = nullptr;
    void** at_;
    decltype(&Set) real_;
};

constexpr int kBar = 16;
float Bar(int x, int from) { return x >= from && x < from + kBar ? 1.5f * kGrey : kGrey; }
const float kHalf = std::log2((1.5f * kGrey + .002f) / (kGrey + .002f)) - .006f;  // what a bar half as bright again comes to

// The bar that only the larger DLSS saw is kept where it is, whichever eye it was, and of the other eye nothing is said.
void OneEyeAlone(bench::Gpu& gpu, const Kind& kind) {
    std::printf("%s\n", kind.name);
    Kept kept;
    const int from = static_cast<int>(kind.width) / 2 - 20;
    std::array<ID3D12Resource*, 2> had{};
    for (int eye = 0; eye < 2; ++eye) {
        Keep(gpu, kind, {eye == 0, eye == 1}, [&](int, int x, int) { return Bar(x, from); }, kept);
        const auto& middle = kept.middle;
        const auto side = static_cast<std::size_t>(eye);
        Check(middle.has[side] && !middle.has[1 - side] && middle.width == kind.width && middle.height == kind.height, "the eye that was drawn, and it alone");
        Check(!middle.dense && !middle.plain && !(middle.stops[0] && middle.stops[1]) && kept.replaced.empty(), "a byte a pixel of one eye is all the room it takes");
        had[side] = middle.stops[side].Get();
        const auto stops = Stops(gpu, middle.stops[side].Get());
        const auto at = [&](int x) { return stops[static_cast<std::size_t>(kind.height / 2 * kind.width) + static_cast<std::size_t>(x)]; };
        std::printf("eye %d: %.3f before the bar, %.3f in it, %.3f after it\n", eye, at(from - 6), at(from + kBar / 2), at(from + kBar + 6));
        Check(std::abs(at(from + kBar / 2) - kHalf) < .02f && std::abs(at(from - 6)) < .015f && std::abs(at(from + kBar + 6)) < .015f, "the bar is there, and nothing beside it");
        const auto& place = middle.place[side];
        Check(std::abs(place[0] * kind.drawn_width - kind.part.left) < .01f && std::abs(place[3] * kind.drawn_height - kind.part.height) < .01f, "and its place in the eye is told");
    }
    Check(had[0] == had[1], "the eye that comes next takes the same room");
}

// Something that the larger one has everywhere: up to the border of an eye, but not of a part of one.
void TheBorder(bench::Gpu& gpu, const Kind& kind) {
    std::printf("%s\n", kind.name);
    Kept kept;
    Keep(gpu, kind, {false, true}, [](int, int, int) { return 1.5f * kGrey; }, kept);
    const auto stops = Stops(gpu, kept.middle.stops[1].Get());
    const auto at = [&](UINT x, UINT y) { return stops[y * kind.width + x]; };
    float least = 9, most = -9, step = 0;
    for (UINT y = 0; y < kind.height; ++y)
        for (UINT x = 0; x < kind.width; ++x) {
            const bool rim = !x || !y || x + 1 == kind.width || y + 1 == kind.height;
            if (rim) least = std::min(least, at(x, y)), most = std::max(most, at(x, y));
            if (x) step = std::max(step, std::abs(at(x, y) - at(x - 1, y)));
        }
    std::printf("at the rim %.3f to %.3f of %.3f, largest step %.3f\n", least, most, kHalf, step);
    if (kind.whole()) Check(least > kHalf - .02f && most < kHalf + .02f, "the rim of an eye has as much as its middle: neither darker nor softer, and nothing of what lies beside it");
    else Check(std::max(std::abs(least), std::abs(most)) < .012f && step < .06f, "a part of an eye ends in nothing, step by step");
}

// Both eyes were drawn, as while an arm is in view: the same part of each, and the pair is whole at once.
void BothEyes(bench::Gpu& gpu, const Kind& kind) {
    std::printf("%s\n", kind.name);
    Kept kept;
    const std::array<int, 2> from{static_cast<int>(kind.width) / 2 - 30, static_cast<int>(kind.width) / 2 + 14};
    Keep(gpu, kind, {true, true}, [&](int eye, int x, int) { return Bar(x, from[static_cast<std::size_t>(eye)]); }, kept);
    Check(kept.middle.has[0] && kept.middle.has[1], "both have it");
    std::string error;
    const auto dense = render::DenseEyes::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, 0, 0, error);
    Must(dense != nullptr, "the larger image is made");
    const auto* const detail = dense->Of(gpu.list.Get(), kept.middle, 5, 0);
    Must(detail && detail->eyes[0] == kept.middle.stops[0].Get() && detail->unit == render::kMostStops, "the detail of the pair is what was kept");
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const auto stops = Stops(gpu, detail->eyes[eye]);
        const auto row = stops.begin() + kind.height / 2 * kind.width;
        Check(std::abs(row[from[eye] + kBar / 2] - kHalf) < .02f && std::abs(row[from[1 - eye] + kBar / 2]) < .015f, "each its own");
    }

    // On the headset's image, half as large again as the picture.
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    bench::ComPtr<ID3D12DescriptorHeap> targets;
    gpu.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets));
    D3D12_RENDER_TARGET_VIEW_DESC view{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_RTV_DIMENSION_TEXTURE2DARRAY};
    view.Texture2DArray.ArraySize = 2;
    gpu.device->CreateRenderTargetView(dense->inner(), &view, targets->GetCPUDescriptorHandleForHeapStart());
    constexpr float grey[4]{kGrey, kGrey, kGrey, 1};
    gpu.list->ClearRenderTargetView(targets->GetCPUDescriptorHandleForHeapStart(), grey, 0, nullptr);
    constexpr UINT kWide = kWidth * 3 / 2, kHigh = kHeight * 3 / 2;
    const auto image = gpu.Make({D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kWide, kHigh, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                 D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET}, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const auto right = [&](double lean) {
        const Lean fewer(lean);
        Must(dense->Finish(gpu.list.Get(), image.Get(), detail, {}, error), "the larger image is drawn");
        gpu.Barrier(image.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto one = gpu.Texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kWide, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_TEXTURE_COPY_LOCATION source{image.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {.SubresourceIndex = 1}}, to{one.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        gpu.list->CopyTextureRegion(&to, 0, 0, 0, &source, nullptr);
        gpu.Barrier(image.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        return gpu.Read(one.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    };
    const auto seen = right(0), fewer = right(1);
    int off = 0;
    for (std::size_t i = 0; i < seen.size(); ++i) off = std::max(off, std::abs(static_cast<int>(bench::Channel(seen[i], 0)) - static_cast<int>(bench::Channel(fewer[i], 0))));
    std::printf("with fewer reads at most %d of 255 off\n", off);
    Check(off <= 1, "the image is the same with fewer reads");
    const auto light = [&](float x) {
        const auto& place = kept.middle.place[1];
        const auto px = static_cast<std::size_t>((place[0] + x / static_cast<float>(kind.width) * place[2]) * kWide), py = static_cast<std::size_t>((place[1] + place[3] / 2) * kHigh);
        const float v = static_cast<float>(bench::Channel(seen[py * kWide + px], 0)) / 255;
        return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
    };
    const float in = light(static_cast<float>(from[1]) + kBar / 2.f), beside = light(static_cast<float>(from[1]) - 8);
    std::printf("in the image %.3f in the bar, %.3f beside it\n", in, beside);
    Check(std::abs(in - kGrey * std::pow(1.5f, 1.3f)) < .02f && std::abs(beside - kGrey) < .012f, "the headset sees it, as strong as today's middles are");
}

// The game's own picture gets a smaller copy of the larger eye, and no other DLSS has to make that one. Both come out of one texture in turn.
void OneTextureInTurn(bench::Gpu& gpu) {
    const auto& kind = kKinds[0];
    constexpr int kEdge = 3 * 40;  // where a pixel of the copy begins too
    constexpr float kLamp = 40;
    const auto light = [](int eye, int x, int y) {
        if (eye) return 2 * kGrey * (1 + .4f * std::sin(static_cast<float>(x) / 9.f));
        if (std::abs(x - 300) < 3 && std::abs(y - 60) < 3) return kLamp;
        return x < kEdge ? kGrey : 2 * kGrey;
    };
    constexpr float kOld = 7;
    const auto picture = Lit(gpu, 2 * kWidth, kHeight + 8, [](int, int) { return kOld; });
    Kept in_turn, at_once;
    std::array<bench::ComPtr<ID3D12Resource>, 2> larger;
    std::array<render::MiddleOutput, 2> both{};
    std::string why;
    for (UINT eye = 0; eye < 2; ++eye) {
        larger[eye] = Lit(gpu, kind.width, kind.height, [&](int x, int y) { return light(static_cast<int>(eye), x, y); });
        const render::MiddlePlace all{eye * kind.drawn_width, 0, kind.drawn_width, kind.drawn_height};
        both[eye] = {larger[eye].Get(), all, all, eye * kWidth, kWidth, kHeight};
        std::array<render::MiddleOutput, 2> alone{};
        alone[eye] = both[eye];
        bench::BarrierSpy spy(gpu);
        Must(render::PutSmaller(gpu.list.Get(), picture.Get(), kOutput, both[eye], why), "the smaller copy is made");
        Must(render::KeepStops(gpu.list.Get(), picture.Get(), kOutput, alone, in_turn.middle, in_turn.replaced, why, eye == 1), "and what it lost is kept");
        for (auto* image : {picture.Get(), larger[eye].Get()}) {
            D3D12_RESOURCE_STATES left{};
            Must(spy.Follows(image, kOutput, left) && left == kOutput, "everything returns to its state");
        }
        gpu.Finish();
        Check(in_turn.middle.has[eye] && in_turn.middle.has[0] && in_turn.middle.has[1] == (eye == 1) && in_turn.middle.width == kind.width, "the eye that came before stays");
    }
    Must(render::KeepStops(gpu.list.Get(), picture.Get(), kOutput, both, at_once.middle, at_once.replaced, why), "the same of both at once");
    gpu.Finish();
    for (std::size_t eye = 0; eye < 2; ++eye)
        Check(Stops(gpu, in_turn.middle.stops[eye].Get()) == Stops(gpu, at_once.middle.stops[eye].Get()) && in_turn.middle.place[eye] == at_once.middle.place[eye], "in turn is as good as at once");

    const auto pixels = gpu.Read(picture.Get(), kOutput);
    const auto of = [&](UINT x, UINT y) {
        DirectX::PackedVector::XMFLOAT3PK packed;
        std::memcpy(&packed, &pixels[y * 2 * kWidth + x], 4);
        DirectX::XMFLOAT3 light_of;
        DirectX::XMStoreFloat3(&light_of, DirectX::PackedVector::XMLoadFloat3PK(&packed));
        return light_of.x;
    };
    const auto held = [](float red) {  // the nearest that the format has
        const float grain = std::exp2(std::floor(std::log2(red)) - 6);
        return std::round(red / grain) * grain;
    };
    float off = 0, sum = 0, was = 0, most = 0;
    for (UINT y = 20; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x) {
            const float at = (static_cast<float>(x) + .5f) * 1.5f - .5f;
            most = std::max(most, of(x, y));
            if (y > 60) off = std::max(off, std::abs(of(kWidth + x, y) / (2 * kGrey * (1 + .4f * std::sin(at / 9.f))) - 1));
            if (y > 60 && std::abs(static_cast<int>(x) - kEdge * 2 / 3) > 4) sum += of(x, y), was += held(static_cast<int>(x) < kEdge * 2 / 3 ? kGrey : 2 * kGrey);
        }
    std::printf("the copy: %.4f off at most, %.4f of its light, %.2f beside the lamp, %.2f in it, %.2f at most\n", off, sum / was, of(200, 44), of(200, 40), most);
    Check(off < .02f && std::abs(sum / was - 1) < .003f, "the copy is where the eye is and as bright as it, no darker by what the format cannot hold");
    Check(of(200, 40) > 10 && of(200, 44) < 2.2f * kGrey && of(200, 44) > 1.8f * kGrey, "and a lamp keeps its edge");
    Check(most < 40.7f, "and is nowhere brighter than it was: the filter goes past the light of what it reads");
    Check(of(0, kHeight) == kOld && of(kWidth, kHeight + 7) == kOld && of(kWidth - 1, 100) < 1 && of(2 * kWidth - 1, 100) < 1, "nothing beside the eyes is written, and nothing of them is left out");

    // Sharp again in the headset: the copy and what it lost make the larger eye.
    const auto stops = Stops(gpu, in_turn.middle.stops[0].Get());
    const auto row = stops.begin() + 200 * kind.width;
    std::printf("beside the edge %.3f and %.3f, further on %.3f\n", row[kEdge - 1], row[kEdge], row[kEdge + 20]);
    // By hand the copy lost -0.201 and 0.124 there, of which the pass against DLSS's grid leaves -0.118 and 0.036.
    Check(std::abs(row[kEdge - 1] + .118f) < .015f && std::abs(row[kEdge] - .036f) < .015f && std::abs(row[kEdge + 20]) < .015f, "an edge gets back what the copy lost");

    auto part = both[0];
    part.drawn.width -= 16;
    Check(!render::PutSmaller(gpu.list.Get(), picture.Get(), kOutput, part, why) && !why.empty(), "a part of an eye cannot stand for all of it");
    gpu.Finish();
}

// An eye drawn wider than its tile that no DLSS made: it is shown as it was drawn, from the corner of a larger picture.
void AWideEyeStandsAsItWasDrawn(bench::Gpu& gpu) {
    constexpr UINT kDrawnWidth = kWidth * 5 / 4;
    constexpr float kBeside = 30;
    const auto wave = [](float share) { return kGrey * (1 + .4f * std::sin(share * 40)); };
    const auto drawn = Lit(gpu, 2 * kWidth, kHeight + 8, [&](int x, int y) {
        return x < static_cast<int>(kDrawnWidth) && y < static_cast<int>(kHeight) ? wave((static_cast<float>(x) + .5f) / kDrawnWidth) : kBeside;
    });
    const auto picture = Lit(gpu, 2 * kWidth, kHeight + 8, [](int, int) { return 7.f; });
    std::string why;
    Must(render::PutPlain(gpu.list.Get(), picture.Get(), kOutput, drawn.Get(), kOutput, kDrawnWidth, kHeight, kWidth, kHeight, why), "it is put in its place");
    Check(!render::PutPlain(gpu.list.Get(), picture.Get(), kOutput, picture.Get(), kOutput, kDrawnWidth, kHeight, kWidth, kHeight, why) && !why.empty(), "not from itself");
    gpu.Finish();
    const auto pixels = gpu.Read(picture.Get(), kOutput);
    float off = 0;
    bool beside = true;
    for (UINT y = 0; y < kHeight + 8; ++y)
        for (UINT x = 0; x < 2 * kWidth; ++x) {
            DirectX::PackedVector::XMFLOAT3PK packed;
            std::memcpy(&packed, &pixels[y * 2 * kWidth + x], 4);
            DirectX::XMFLOAT3 light;
            DirectX::XMStoreFloat3(&light, DirectX::PackedVector::XMLoadFloat3PK(&packed));
            if (x < kWidth && y < kHeight) off = std::max(off, std::abs(light.x / wave((static_cast<float>(x) + .5f) / kWidth) - 1));
            else beside = beside && light.x == 7;
        }
    std::printf("the eye as it was drawn: %.4f off at most\n", off);
    Check(off < .02f && beside, "all of it and nothing of what lies beside it");
}

// Grass, an edge and a lamp, in both eyes: the passes that read less make the same copy, and keep the same of what it lost. Where the larger eye has not
// three pixels for two of the picture, or covers only a part of it, they are not taken.
// What a pixel of the smaller copy ought to be, three pixels for two: the filter of eye_stops.hlsl with each pixel of the larger picture held by itself.
float Exact(const Light& light, int x, int y) {
    const auto counts = [](int from, float centre) {
        const float d = std::abs(static_cast<float>(from) - centre) / 1.5f;
        return d < 1 ? (1.5f * d - 2.5f) * d * d + 1 : d < 2 ? ((-.5f * d + 2.5f) * d - 4) * d + 2 : 0.f;
    };
    const float across = (static_cast<float>(x) + .5f) * 1.5f - .5f, down = (static_cast<float>(y) + .5f) * 1.5f - .5f;
    float sum = 0, all = 0, low = 1, high = 0;
    for (int j = static_cast<int>(down) - 3; j <= static_cast<int>(down) + 4; ++j)
        for (int i = static_cast<int>(across) - 3; i <= static_cast<int>(across) + 4; ++i) {
            const float wide = counts(i, across), tall = counts(j, down);
            if (wide < 0 && tall < 0) continue;  // the corners
            const float value = light(std::clamp(i, 0, 383), std::clamp(j, 0, 287));
            const DirectX::PackedVector::XMFLOAT3PK packed(value, value, value);
            DirectX::XMFLOAT3 is;
            DirectX::XMStoreFloat3(&is, DirectX::PackedVector::XMLoadFloat3PK(&packed));
            const float held = is.x / (1 + is.x);
            sum += wide * tall * held, all += wide * tall;
            if (wide * tall > 1e-6f) low = std::min(low, held), high = std::max(high, held);
        }
    const float made = std::clamp(sum / all, low, high);
    return made / (1 - made);
}

void FewerReadsMakeTheSame(bench::Gpu& gpu) {
    struct Made { std::vector<float> copy; std::array<std::vector<float>, 2> stops; std::set<ID3D12PipelineState*> passes; };
    const auto grass = [](int eye, int x, int y) {
        auto seed = static_cast<unsigned>(x * 7919 + y * 104729 + eye * 1299709);
        seed = (seed ^ (seed >> 13)) * 1274126177u;
        const float blade = .5f + static_cast<float>((seed >> 8) % 1000) / 1000;
        if (std::abs(x - 300) < 3 && std::abs(y - 60) < 3) return 40.f;
        return (x < 121 ? kGrey : 2 * kGrey) * (y < 140 ? blade : 1 + .4f * std::sin(static_cast<float>(x + y) / 5));
    };
    // `copied`: the copy itself is judged, else what it lost, which then comes from the same copy.
    const auto run = [&](const Kind& kind, double lean, bool copied) {
        const Lean fewer(lean);
        const auto picture = Lit(gpu, 2 * kWidth, kHeight, [&](int x, int y) { return copied ? 7.f : grass(x / static_cast<int>(kWidth), x % static_cast<int>(kWidth) * 3 / 2, y * 3 / 2); });
        std::array<bench::ComPtr<ID3D12Resource>, 2> larger;
        std::array<render::MiddleOutput, 2> both{};
        for (UINT eye = 0; eye < 2; ++eye) {
            larger[eye] = Lit(gpu, kind.width, kind.height, [&](int x, int y) { return grass(static_cast<int>(eye), x, y); });
            auto part = kind.part;
            part.left += eye * kind.drawn_width;
            both[eye] = {larger[eye].Get(), part, {eye * kind.drawn_width, 0, kind.drawn_width, kind.drawn_height}, eye * kWidth, kWidth, kHeight};
        }
        Made made;
        Kept kept;
        std::string why;
        {
            PassSpy spy(gpu);
            if (copied) for (const auto& eye : both) Must(render::PutSmaller(gpu.list.Get(), picture.Get(), kOutput, eye, why), "the smaller copy is made");
            else Must(render::KeepStops(gpu.list.Get(), picture.Get(), kOutput, both, kept.middle, kept.replaced, why), "what the copy lost is kept");
            made.passes = spy.seen;
        }
        gpu.Finish();
        if (copied) {
            for (const auto& pixel : gpu.Read(picture.Get(), kOutput)) {
                DirectX::PackedVector::XMFLOAT3PK packed;
                std::memcpy(&packed, &pixel, 4);
                DirectX::XMFLOAT3 light;
                DirectX::XMStoreFloat3(&light, DirectX::PackedVector::XMLoadFloat3PK(&packed));
                made.copy.push_back(light.x);
            }
        } else {
            for (std::size_t eye = 0; eye < 2; ++eye) made.stops[eye] = Stops(gpu, kept.middle.stops[eye].Get());
        }
        return made;
    };
    const auto copy = run(kKinds[0], 0, true), leaner = run(kKinds[0], 1, true);
    // Beside a lamp the copy of today mixes neighbours before it holds them and comes out a little dark. The other one holds each by itself.
    double sum = 0;
    float most = 0, today = 0, exact = 0;
    for (std::size_t i = 0; i < copy.copy.size(); ++i) {
        const int x = static_cast<int>(i % (2 * kWidth)), y = static_cast<int>(i / (2 * kWidth)), eye = x / static_cast<int>(kWidth);
        const float ought = Exact([&](int across, int down) { return grass(eye, across, down); }, x % static_cast<int>(kWidth), y);
        const float off = std::abs(std::log2(leaner.copy[i] / copy.copy[i]));
        sum += off / static_cast<double>(copy.copy.size()), most = std::max(most, off);
        today = std::max(today, std::abs(std::log2(copy.copy[i] / ought))), exact = std::max(exact, std::abs(std::log2(leaner.copy[i] / ought)));
    }
    std::printf("the copy with fewer reads: %.4f stops off on average, %.3f at most; from the exact one %.3f, today's %.3f\n", sum, most, exact, today);
    Check(copy.passes.size() == 1 && leaner.passes.size() == 1 && copy.passes != leaner.passes, "another pass makes the copy");
    Check(run(kKinds[0], render::MiddleWays::kLean, true).passes == leaner.passes, "and every opening starts with that one");
    Check(sum < .01, "the same copy: what is left of the difference is far less than what the headset gets back for it");
    Check(exact < .03f && exact <= today, "and it is the exact one, to the last step of its eleven bits");
    const auto lost = run(kKinds[0], 0, false), fewer = run(kKinds[0], 1, false);
    Check(lost.passes.size() == 2 && fewer.passes.size() == 2 && lost.passes != fewer.passes, "another pass finds what it lost, and the one against the grid stays");
    // A read between pixels knows its place to 1/256 of one, so beside the lamp today's is up to .04 stops off. The other one reads whole pixels.
    for (std::size_t eye = 0; eye < 2; ++eye) {
        float off = 0, beside = 0;
        for (std::size_t i = 0; i < lost.stops[eye].size(); ++i) {
            const int x = static_cast<int>(i % kKinds[0].width), y = static_cast<int>(i / kKinds[0].width);
            auto& most_here = std::abs(x - 300) < 16 && std::abs(y - 60) < 16 ? beside : off;
            most_here = std::max(most_here, std::abs(lost.stops[eye][i] - fewer.stops[eye][i]));
        }
        std::printf("eye %zu: what it lost at most %.4f stops off, beside the lamp %.4f\n", eye, off, beside);
        Check(off < 1.1f * render::kMostStops / 127, "the same is kept, but for the last step of a byte");
        Check(beside < .04f + 1.1f * render::kMostStops / 127, "and beside a lamp but for what a read between pixels is off there");
    }
    const auto part = run(kKinds[2], 0, false), same = run(kKinds[2], 1, false);
    Check(part.passes == same.passes && part.stops == same.stops, "a part of an eye keeps its own passes");
}

// Leaves and grass are told apart by the depth alone, and only they lose detail (`middle.plants`). Of each eye: a slope up to a far ridge, a post in
// front of it, and a shrub, where every pixel is somewhere else.
void OnlyPlantsLoseTheirDetail(bench::Gpu& gpu) {
    const auto shrub = [](float x, float y) { return x >= 24 && x < 84 && y >= 50 && y < 110; };
    const auto beyond = [](float x, float y) { return x < 10 || x >= 98 || y < 36 || y >= 124; };  // of anything that the shrub may still touch
    for (const Kind& kind : {kKinds[0], kKinds[3]}) {
        std::printf("%s\n", kind.name);
        const UINT wide = kind.drawn_width, high = kind.drawn_height;
        std::vector<Pixel> pixels(2 * wide * high);
        std::uint32_t random = 7;
        for (UINT y = 0; y < high; ++y)
            for (UINT x = 0; x < 2 * wide; ++x) {
                random = random * 1664525 + 1013904223;
                const auto across = static_cast<float>(x % wide), down = static_cast<float>(y);
                float depth = down < 20 ? 0.f : .0004f + .00002f * (down - 20) + .000003f * across;  // sky above the ridge
                if (across >= 130 && across < 150) depth = .02f;
                if (shrub(across, down)) depth = .004f * (1 + .5f * static_cast<float>(random >> 16) / 65536);
                std::memcpy(&pixels[y * 2 * wide + x], &depth, 4);
            }
        render::PairMotion motion;
        const auto from = gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * wide, pixels, D3D12_RESOURCE_STATE_COPY_SOURCE);
        motion.depth = gpu.Texture(DXGI_FORMAT_R32_FLOAT, 2 * wide, high, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.list->CopyResource(motion.depth.Get(), from.Get());
        gpu.Barrier(motion.depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kOutput);
        gpu.Finish();
        motion.width = wide, motion.height = high;
        const auto waves = [&](int, int x, int) { return kGrey * (1 + .3f * std::cos(6.2831853f * .189f * static_cast<float>(x))); };
        const auto with = [&](double plants, double only, std::array<bool, 2> eyes, Kept& kept) {
            const std::atomic<double> less = plants, which = only;
            render::MiddleWays::plants = &less, render::MiddleWays::eyes = &which;
            Keep(gpu, kind, eyes, waves, kept, 4, &motion);
            render::MiddleWays::plants = render::MiddleWays::eyes = nullptr;
            std::array<std::vector<float>, 2> stops;
            for (std::size_t eye = 0; eye < 2; ++eye) if (eyes[eye]) stops[eye] = Stops(gpu, kept.middle.stops[eye].Get());
            return stops;
        };
        Kept none, all, some, left, alone;
        const auto was = with(0, 0, {true, true}, none), gone = with(1, 0, {true, true}, all), half = with(.5, 0, {true, true}, some), one = with(1, 1, {true, true}, left);
        const auto right = with(1, 0, {false, true}, alone);
        Check(!none.middle.plants && all.middle.plants, "nothing is made of it until it is asked for");
        const auto marks = Raw(gpu, all.middle.plants.Get());
        const auto size = all.middle.plants->GetDesc();
        const auto& part = kind.part;
        int least = 255, most = 0;
        for (UINT y = 0; y < size.Height; ++y)
            for (UINT x = 0; x < size.Width; ++x) {
                const float across = static_cast<float>(part.left + 2 * (x % (size.Width / 2))) + 1, down = static_cast<float>(part.top + 2 * y) + 1;
                const int mark = marks[y * size.Width + x];
                if (across > 34 && across < 74 && down > 60 && down < 100) least = std::min(least, mark);
                if (beyond(across, down)) most = std::max(most, mark);
            }
        std::printf("marks: %d of 255 at least in the shrub, %d at most on the slope, its ridge and the post\n", least, most);
        Check(least > 230 && most < 6, "the shrub is told from all else");
        float stays = 0, rest = 0, middle = 0, other = 0, lone = 0;
        for (std::size_t eye = 0; eye < 2; ++eye)
            for (UINT y = 0; y < kind.height; ++y)
                for (UINT x = 0; x < kind.width; ++x) {
                    const float across = static_cast<float>(part.left) + (static_cast<float>(x) + .5f) / static_cast<float>(kind.width) * static_cast<float>(part.width),
                                down = static_cast<float>(part.top) + (static_cast<float>(y) + .5f) / static_cast<float>(kind.height) * static_cast<float>(part.height);
                    const auto i = y * kind.width + x;
                    if (beyond(across, down)) stays = std::max(stays, std::abs(gone[eye][i] - was[eye][i]));
                    if (across > 36 && across < 72 && down > 62 && down < 98) {
                        rest = std::max(rest, std::abs(gone[eye][i])), middle = std::max(middle, std::abs(half[eye][i] - was[eye][i] / 2));
                        if (eye) lone = std::max(lone, std::abs(right[eye][i]));
                    }
                    other = std::max(other, std::abs(one[eye][i] - (eye ? was : gone)[eye][i]));
                }
        std::printf("beyond it %.4f off, in it %.4f left, %.4f with one eye alone, half of it %.4f off\n", stays, rest, lone, middle);
        Check(stays < .02f, "all else keeps its detail");
        Check(rest < .06f && lone < .06f, "the shrub has none of it, whichever eyes were drawn");
        Check(middle < .04f, "and half of it where half is asked for");
        Check(other == 0, "a trial can have it in one eye");
        const auto off = with(0, 0, {true, true}, all);
        Check(off == was, "without it all is as before, to the last bit");
    }
}

// Grass stands low over the ground, trees and bushes high (`middle.trees`). A flat field seen from 1.7 metres, whose every pixel is some way up to 30 cm
// over the ground in the grass; and a tree six metres away, twice as high as the eye. Both are leaves to the depth alone.
void TreesKeepTheirDetailAndGrassDoesNot(bench::Gpu& gpu) {
    const Kind& kind = kKinds[1];
    const UINT wide = kind.drawn_width, high = kind.drawn_height;
    constexpr float kEye = 1.7f, kNear = .05f, kStep = 1 / 128.f;
    const auto grass = [](UINT x, UINT y) { return x >= 20 && x < 100 && y >= 140; };
    const auto tree = [](UINT x, UINT y) { return x >= 150 && x < 230 && y >= 20 && y < 132; };
    std::vector<Pixel> pixels(2 * wide * high);
    std::uint32_t random = 7;
    for (UINT y = 0; y < high; ++y)
        for (UINT x = 0; x < 2 * wide; ++x) {
            random = random * 1664525 + 1013904223;
            const float some = static_cast<float>(random >> 16) / 65536, down = (static_cast<float>(y) + .5f - 96) * kStep;
            float distance = down > 0 ? kEye / down : 0;  // 0: the sky
            if (grass(x % wide, y)) distance = (kEye - .3f * some) / down;
            if (tree(x % wide, y)) distance = 6 + .6f * some;
            const float depth = distance > 0 ? kNear / distance : 0;
            std::memcpy(&pixels[y * 2 * wide + x], &depth, 4);
        }
    render::PairMotion motion;
    const auto from = gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * wide, pixels, D3D12_RESOURCE_STATE_COPY_SOURCE);
    motion.depth = gpu.Texture(DXGI_FORMAT_R32_FLOAT, 2 * wide, high, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    gpu.list->CopyResource(motion.depth.Get(), from.Get());
    gpu.Barrier(motion.depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kOutput);
    gpu.Finish();
    motion.width = wide, motion.height = high;
    const render::Stand level{{-1, .75f, kStep, -kStep}, {0, 1, 0}, kNear, -kEye};
    // The least and the most of the marks well inside each, of one eye. An eye alone stands in the left tile.
    const auto marked = [&](const render::Stand& stand, double trees, std::array<bool, 2> eyes, std::size_t eye) {
        const std::atomic<double> less = 1, too = trees;
        Kept kept;
        render::MiddleWays::plants = &less, render::MiddleWays::trees = &too;
        Keep(gpu, kind, eyes, [](int, int, int) { return kGrey; }, kept, 4, &motion, {stand, stand});
        render::MiddleWays::plants = render::MiddleWays::trees = nullptr;
        const auto marks = Raw(gpu, kept.middle.plants.Get());
        const auto size = kept.middle.plants->GetDesc();
        std::array<std::array<int, 2>, 2> found{{{255, 0}, {255, 0}}};
        for (UINT y = 0; y < high / 2; ++y)
            for (UINT x = 0; x < wide / 2; ++x)
                for (const bool leaf : {false, true}) {
                    const auto in = [&](UINT across, UINT down) { return leaf ? tree(across, down) : grass(across, down); };
                    const UINT under = leaf ? 32 : 16;  // the foot of the tree is as low as the grass
                    if (2 * y + under >= high || !in(2 * x - 16, 2 * y) || !in(2 * x + 16, 2 * y) || !in(2 * x, 2 * y - 16) || !in(2 * x, 2 * y + under)) continue;
                    const int mark = marks[static_cast<std::size_t>(y * size.Width + eye * size.Width / 2 + x)];
                    auto& [least, most] = found[leaf];
                    least = std::min(least, mark), most = std::max(most, mark);
                }
        std::printf("eye %zu: grass %d to %d of 255, the tree %d to %d\n", eye, found[0][0], found[0][1], found[1][0], found[1][1]);
        return found;
    };
    for (const std::size_t eye : {0u, 1u}) {
        const auto [grassy, leafy] = marked(level, 0, {true, true}, eye);
        Check(grassy[0] > 200 && leafy[1] < 40, "grass is marked, and the tree is not");
    }
    const auto alone = marked(level, 0, {false, true}, 1);
    Check(alone[0][0] > 200 && alone[1][1] < 40, "nor with one eye alone, which stands in the other's place");
    auto somewhere = level;
    somewhere.feet = render::kNoFeet;
    const auto lost = marked(somewhere, 0, {true, true}, 0);
    Check(lost[0][0] > 200 && lost[1][1] < 40, "nor where nobody knows the player's feet");
    const auto asked = marked(level, 1, {true, true}, 0), unknown = marked({}, 0, {true, true}, 0);
    Check(asked[0][0] > 200 && asked[1][0] > 200, "both are where a trial asks for both");
    Check(unknown[0][0] > 200 && unknown[1][0] > 200, "and where the eye's stand is not known");
}

void WhatIsMissingIsNotShown(bench::Gpu& gpu) {
    Kept kept;
    const auto grey = [](int, int, int) { return kGrey; };
    Keep(gpu, kKinds[0], {true, false}, grey, kept);
    std::string error, why;
    const auto dense = render::DenseEyes::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, 0, 0, error);
    Check(!dense->Of(gpu.list.Get(), kept.middle, 5, 0), "detail in one eye alone is not shown");
    const auto picture = Lit(gpu, 2 * kWidth, kHeight, [](int, int) { return kGrey; });
    Check(!render::KeepStops(gpu.list.Get(), picture.Get(), kOutput, {}, kept.middle, kept.replaced, why) && !kept.middle.width && !kept.middle.has[0] && !why.empty(),
          "a pair without any has none, and says why");
    // Black: DLSS made nothing.
    Keep(gpu, kKinds[0], {true, false}, [](int, int, int) { return 0.f; }, kept);
    const auto stops = Stops(gpu, kept.middle.stops[0].Get());
    Check(std::ranges::all_of(stops, [](float x) { return x == 0; }), "what DLSS never made changes nothing");
    gpu.Finish();
    const auto bytes = [&](UINT64 name_width, UINT height) {
        std::string reason;
        return render::LargerEye(picture.Get(), 0, static_cast<UINT>(name_width), height, reason);
    };
    auto* const one = bytes(384, 288);
    Must(one && bytes(384, 288) == one, "the picture holds what DLSS writes to");
    one->AddRef();
    render::LetGo(picture.Get(), 384, 288);
    Check(!one->Release(), "and lets go of it when nobody needs that size any more");
}

}  // namespace

int main() {
    bench::Gpu gpu;
    for (const auto& kind : kKinds) OneEyeAlone(gpu, kind), TheBorder(gpu, kind), BothEyes(gpu, kind);
    OneTextureInTurn(gpu);
    FewerReadsMakeTheSame(gpu);
    OnlyPlantsLoseTheirDetail(gpu);
    TreesKeepTheirDetailAndGrassDoesNot(gpu);
    WhatIsMissingIsNotShown(gpu);
    AWideEyeStandsAsItWasDrawn(gpu);
    render::ForgetStops();
    return 0;
}
