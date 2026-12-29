// `own.quads`: where the plan of a made picture says that four of its texels are one surface, the picture and its detail take its word for it and read
// less. Both must come out as they did when every pixel looked for itself, and the plan must say it for nearly all of a view.
#include <atomic>
#include <string>
#include <vector>

#include "frame_warp_bench.h"

namespace {

constexpr UINT kWide = kEye * 3 / 2, kHigh = kHeight * 3 / 2;  // of the detail: three pixels for two of the picture
constexpr auto kReads = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

struct Case {
    const char* name;
    Scene before, newest;
    float way, part;                // of the head since the pair before, and of the time between the two
    int even = 0;                   // of 100 texels, at least so many are said to be one surface
    std::array<float, 3> later{};   // of the eye until the picture is seen
    unsigned flash = 0;             // how much brighter the older picture is
    float wall = 0;                 // how far the wall came, in pixels
};

struct Made {
    std::vector<Pixel> picture;
    std::array<std::vector<float>, 2> detail;
    int even = 0;  // of 100 texels
};

// As uneven as can be from one pixel to the next: a place read wrongly shows at once.
std::vector<Pixel> Rough(unsigned seed) {
    std::vector<Pixel> words(std::size_t{kWide} * kHigh);
    for (std::size_t i = 0; i < words.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float value = static_cast<float>(seed >> 16) / 32767.5f - 1;
        std::memcpy(&words[i], &value, 4);
    }
    return words;
}

Made Make(bench::Gpu& gpu, const Drawn& a, const Drawn& b, const Case& of, double quads) {
    const std::atomic<double> chosen = quads;
    render::FrameWarp::quads = &chosen;
    std::string error;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error);
    Must(warp != nullptr, "the passes are made");
    std::array<std::array<bench::ComPtr<ID3D12Resource>, 2>, 3> held;  // of the pair before, the newest, and what is made
    std::array<render::MiddleDetail, 3> details;
    for (unsigned which = 0; which < 3; ++which) {
        details[which].width = kWide, details[which].height = kHigh, details[which].place = {{{0, 0, 1, 1}, {0, 0, 1, 1}}};
        for (unsigned eye = 0; eye < 2; ++eye) {
            held[which][eye] = which < 2 ? gpu.Picture(DXGI_FORMAT_R32_FLOAT, kWide, Rough(7 + which * 2 + eye), kReads)
                                         : gpu.Texture(DXGI_FORMAT_R16_FLOAT, kWide, kHigh, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kReads);
            details[which].eyes[eye] = held[which][eye].Get();
        }
    }
    const auto eyes = Eyes(of.way, 0);
    auto* const list = gpu.list.Get();
    const render::FrameWarp::Middles middles{details[0], details[1], details[2]};
    Must(warp->RecordMotion(list, a.motion, eyes, nullptr, nullptr, error) && warp->RecordMotion(list, b.motion, eyes, a.picture.Get(), b.picture.Get(), error) &&
             warp->RecordPicture(list, a.picture.Get(), b.picture.Get(), of.part, error, &middles, {{of.later, of.later}, {}}), "a picture and its detail");
    gpu.Finish();
    Made made;
    made.picture = gpu.Raw(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
    for (unsigned eye = 0; eye < 2; ++eye)
        for (const auto two : gpu.Raw(held[2][eye].Get(), kReads))
            for (const auto half : {two & 0xffff, two >> 16}) made.detail[eye].push_back(DirectX::PackedVector::XMConvertHalfToFloat(static_cast<DirectX::PackedVector::HALF>(half)));
    std::size_t all = 0, even = 0;
    warp->Own([&](const std::string& what, UINT, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
        if (what != "mark") return;
        for (const auto word : gpu.Raw(texture, state)) ++all, even += (word & render::FrameWarp::kEven) != 0;
    });
    made.even = static_cast<int>(even * 100 / all);
    render::FrameWarp::quads = nullptr;
    return made;
}

Drawn Brighter(bench::Gpu& gpu, Drawn drawn, unsigned by) {
    if (!by) return drawn;
    auto pixels = gpu.Raw(drawn.picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    for (auto& pixel : pixels)
        pixel = bench::Bytes(std::min(255u, bench::Channel(pixel, 0) + by), std::min(255u, bench::Channel(pixel, 1) + by), std::min(255u, bench::Channel(pixel, 2) + by), 255);
    drawn.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, pixels, D3D12_RESOURCE_STATE_COPY_DEST);
    return drawn;
}

void TheSame(bench::Gpu& gpu, const Case& of) {
    const auto a = Brighter(gpu, Draw(gpu, of.before, kEye, kHeight, of.wall), of.flash), b = Draw(gpu, of.newest, kEye, kHeight, of.wall);
    const auto itself = Make(gpu, a, b, of, 0), told = Make(gpu, a, b, of, 1);
    int worst = 0;
    for (std::size_t i = 0; i < told.picture.size(); ++i)
        for (unsigned channel = 0; channel < 3; ++channel)
            worst = std::max(worst, std::abs(static_cast<int>(bench::Channel(told.picture[i], channel)) - static_cast<int>(bench::Channel(itself.picture[i], channel))));
    float off = 0;
    double sum = 0;
    for (unsigned eye = 0; eye < 2; ++eye)
        for (std::size_t i = 0; i < told.detail[eye].size(); ++i) {
            const float one = std::abs(told.detail[eye][i] - itself.detail[eye][i]);
            off = std::max(off, one), sum += one;
        }
    const double mean = sum / static_cast<double>(2 * told.detail[0].size());
    std::printf("%s: %d of 100 texels even; the picture off by %d at most, the detail by %.4f and %.5f on average\n", of.name, told.even, worst, off, mean);
    Check(itself.even == 0, "without the switch the plan says nothing");
    Check(told.even >= of.even, "it says one surface for most of the view");
    Check(worst <= 2, "the picture is the same");
    Check(off <= .04f && mean <= .002, "and so is its detail");
}

}  // namespace

int main() {
    bench::Gpu gpu;
    const Scene stands{{60, 60}, {0, 0}}, before{{40, 90}, {16, -12}}, newest{{56, 78}, {16, -12}};
    const Scene still_before{{60, 60}, {-8, -8}}, still{{52, 52}, {-8, -8}};
    // (10 cm of the head move the square 8 pixels and the wall, twenty times as far, .4)
    for (const Case& of : {Case{"nothing moves", stands, stands, 0, .5f, 90},
                           Case{"the head moves", still_before, still, .1f, .5f, 60, {}, 0, -.4f},
                           Case{"a thing goes across", before, newest, 0, .3333f, 60},
                           Case{"at the pair's own time", before, newest, 0, 1, 60},
                           Case{"past the pair", before, newest, 0, 1.4f, 50},
                           Case{"the eye goes on", stands, stands, 0, .5f, 60, {.05f, 0, 0}},
                           Case{"a shot lights the older one", before, newest, 0, .5f, 60, {}, 60},
                           Case{"the same at the pair's own time", before, newest, 0, 1, 60, {}, 60}})
        TheSame(gpu, of);
    return 0;
}
