// A picture of the ring drawn into the image that the headset gives: the colours that were in the game, times the light,
// or one part of them. The ring and the blit work together here, as they do for the subtitles. Software D3D12.
#include "render/region_blit.h"

#include <algorithm>
#include <cmath>

#include "region_bench.h"
#include "render/region_ring.h"

using namespace bench;

namespace {

constexpr UINT kWidth = 32, kHeight = 16;
constexpr core::PixelRect kBox{4, 2, 16, 8};
constexpr core::PixelRect kPart{6, 4, 8, 4};  // a part of the picture the ring holds
constexpr auto kShaderRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;

struct Color { unsigned r, g, b, a; };

// A line of text that fades in across the box, like premultiplied alpha: the colours stay under it.
Color Text(UINT x, UINT y) {
    const unsigned a = 32 + 14 * x;
    return {a / 2 + 3 * y, a / 3 + 5 * y, a * (y + 1) / 8, a};
}

// What the game's texture holds, in the byte order of its format, with opaque noise around the box.
std::vector<Pixel> Game(bool blue_first) {
    std::vector<Pixel> pixels;
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const bool inside = x >= kBox.left && x < kBox.left + kBox.width && y >= kBox.top && y < kBox.top + kBox.height;
            const auto c = inside ? Text(x - kBox.left, y - kBox.top) : Color{x * 8 + 1, y * 16 + 2, 77, 255};
            pixels.push_back(blue_first ? Bytes(c.b, c.g, c.r, c.a) : Bytes(c.r, c.g, c.b, c.a));
        }
    }
    return pixels;
}

float Decode(unsigned value) {
    const float c = value / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

unsigned Encode(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return static_cast<unsigned>(std::lround(255 * (c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f)));
}

// The colours of the picture that the image is to hold: the same, times the light. An sRGB image holds them encoded, and
// the light is in the light itself, not in the codes; the alpha is only ever multiplied. `part` is where they are read from.
std::vector<Color> Lit(float light, bool srgb, core::PixelRect part = {0, 0, kBox.width, kBox.height}) {
    std::vector<Color> lit;
    for (UINT y = 0; y < part.height; ++y) {
        for (UINT x = 0; x < part.width; ++x) {
            const auto c = Text(x + part.left, y + part.top);
            const auto channel = [&](unsigned value) { return srgb ? Encode(Decode(value) * light) : static_cast<unsigned>(std::lround(value * light)); };
            lit.push_back({channel(c.r), channel(c.g), channel(c.b), static_cast<unsigned>(std::lround(c.a * light))});
        }
    }
    return lit;
}

// The worst difference between an image of four bytes a pixel and what it should hold.
unsigned Off(const std::vector<Pixel>& image, const std::vector<Color>& want, bool blue_first) {
    unsigned worst = 0;
    for (std::size_t i = 0; i < want.size(); ++i) {
        const unsigned seen[]{Channel(image[i], 0), Channel(image[i], 1), Channel(image[i], 2), Channel(image[i], 3)};
        const unsigned wanted[]{blue_first ? want[i].b : want[i].r, want[i].g, blue_first ? want[i].r : want[i].b, want[i].a};
        for (int c = 0; c < 4; ++c) worst = std::max(worst, seen[c] > wanted[c] ? seen[c] - wanted[c] : wanted[c] - seen[c]);
    }
    return worst;
}

struct Case {
    const char* name;
    DXGI_FORMAT source, target, image;  // the game's texture, what the headset draws as, how its images are made
    bool source_blue_first;
};

}  // namespace

int main() {
    Gpu gpu;
    BarrierSpy spy(gpu);
    std::string error;
    auto ring = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error);
    Must(ring != nullptr, error.c_str());

    const Case cases[]{
        {"an sRGB image", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_TYPELESS, false},
        {"a UNORM image", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, false},
        {"a UNORM image, from a texture of blue first", DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_TYPELESS, true},
        {"an sRGB image, from a texture of blue first", DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_TYPELESS, true},
        {"an sRGB image of blue first", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_TYPELESS, false},
    };
    for (const auto& c : cases) {
        const bool srgb = c.target == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || c.target == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        const bool image_blue_first = c.target == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        const auto game = gpu.Picture(c.source, kWidth, Game(c.source_blue_first), kShaderRead);
        Must(ring->Push(game.Get(), kShaderRead, kBox), "a box to draw");
        gpu.Wait();
        const auto held = ring->Newest().picture;
        auto blit = render::RegionBlit::Create(gpu.device.Get(), c.target, error);
        const auto view = blit ? blit->Bind(held->texture.Get(), error) : nullptr;
        Must(blit && view, error.c_str());
        const auto image = gpu.Texture(c.image, kBox.width, kBox.height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);

        unsigned worst = 0;
        for (const float light : {1.0f, 0.5f, 0.25f, 0.0f, 3.0f, -1.0f}) {  // the last two are kept to what a light can be
            spy.seen.clear();
            Must(blit->Record(gpu.list.Get(), *view, image.Get(), light, {}, error), error.c_str());
            D3D12_RESOURCE_STATES left{};
            Must(spy.Count(image.Get()) == 0 && spy.Count(held->texture.Get()) == 2 &&
                     spy.Follows(held->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, left) && left == D3D12_RESOURCE_STATE_COPY_DEST,
                 "the image is not touched, and the picture is in COPY_DEST before and after");
            const auto drawn = gpu.Read(image.Get(), kTarget);
            worst = std::max(worst, Off(drawn, Lit(std::clamp(light, 0.0f, 1.0f), srgb), image_blue_first));
        }
        std::printf("%s: off by %u at most\n", c.name, worst);
        Check(worst <= 1, (std::string(c.name) + ": the colours and the alpha are the picture's, times the light").c_str());

        // One part of the picture, into an image of that part's size: what the box of a prompt is drawn from.
        const auto part = gpu.Texture(c.image, kPart.width, kPart.height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
        unsigned off = 0;
        for (const float light : {1.0f, 0.5f, 0.0f}) {
            Must(blit->Record(gpu.list.Get(), *view, part.Get(), light, kPart, error), error.c_str());
            off = std::max(off, Off(gpu.Read(part.Get(), kTarget), Lit(std::clamp(light, 0.0f, 1.0f), srgb, kPart), image_blue_first));
        }
        Check(off <= 1, (std::string(c.name) + ": a part of the picture is drawn as that part, pixel for pixel").c_str());
        Must(blit->Record(gpu.list.Get(), *view, image.Get(), 1, kPart, error), "a variable crop in a fixed-size image");
        const auto fixed = gpu.Read(image.Get(), kTarget);
        std::vector<Pixel> used;
        for (UINT y = 0; y < kPart.height; ++y) {
            auto row = fixed.begin() + y * kBox.width;
            used.insert(used.end(), row, row + kPart.width);
        }
        Check(Off(used, Lit(1, srgb, kPart), image_blue_first) <= 1, "the cropped image starts at the top left");
        Check(!blit->Record(gpu.list.Get(), *view, part.Get(), 1, {0, 0, 9, 4}, error) &&
                  !blit->Record(gpu.list.Get(), *view, part.Get(), 1, {kBox.width - 2, 0, 8, 4}, error),
              "an image smaller than the part, or a part beyond the picture, is refused");
    }

    Check(!render::RegionBlit::Create(gpu.device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, error) && !error.empty(), "an image of 16 bits is refused");
    auto blit = render::RegionBlit::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, error);
    const auto held = ring->Newest().picture;
    const auto other = gpu.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, kBox.width, kBox.height, D3D12_RESOURCE_FLAG_NONE, kShaderRead);
    Check(!blit->Bind(other.Get(), error), "so is a picture of 16 bits");
    const auto view = blit->Bind(held->texture.Get(), error);
    const auto narrow = gpu.Texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kBox.width - 1, kBox.height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    const auto plain = gpu.Texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kBox.width, kBox.height, D3D12_RESOURCE_FLAG_NONE, kShaderRead);
    Check(!blit->Record(gpu.list.Get(), *view, narrow.Get(), 1, {}, error) && !blit->Record(gpu.list.Get(), *view, plain.Get(), 1, {}, error),
          "an image of another size, or one that cannot be drawn into, is refused");
}
