// The picture between two pairs, on software D3D12: a square in front of a wall, drawn twice, and what stands between the two.
#include "frame_warp_bench.h"

namespace {

// A plain wall two metres away, in a picture that gets darker toward its sides, as the game's do.
constexpr float kNearWall = 2;
Drawn DarkSides(bench::Gpu& gpu, float came) {
    std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
    for (std::size_t i = 0; i < picture.size(); ++i) {
        const int at = static_cast<int>(i % kEye), side = std::min(at, static_cast<int>(kEye) - 1 - at);
        const auto light = static_cast<unsigned>(100 + 6 * std::min(side, 16));
        picture[i] = bench::Bytes(light, light, light, 255);
        const float near_over = kNear / kNearWall;
        std::memcpy(&depth[i], &near_over, 4);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-came / kEye / (i / kEye % 2 ? -1.f : -.5f));
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight}};
}

// A sleeve over a glove, five centimetres behind it. Both go right, the sleeve faster: at the newest pair it covers more of the glove.
constexpr float kSleeve = 1, kGlove = 1.05f;
constexpr int kSleeveCame = 36, kGloveCame = 28;
constexpr Pixel kGreen = bench::Bytes(20, 200, 20, 255);

Drawn Sleeve(bench::Gpu& gpu, int sleeve_end, int glove_end) {
    std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
    for (std::size_t i = 0; i < picture.size(); ++i) {
        const int at = static_cast<int>(i % kEye);
        const bool sleeve = at < sleeve_end, glove = !sleeve && at < glove_end;
        picture[i] = sleeve ? kRed : glove ? kGreen : bench::Bytes(40, 60, 90, 255);
        const float near_over = kNear / (sleeve ? kSleeve : glove ? kGlove : kWall);
        std::memcpy(&depth[i], &near_over, 4);
        const auto came = static_cast<float>(sleeve ? kSleeveCame : glove ? kGloveCame : 0);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-came / kEye / (i / kEye % 2 ? -1.f : -.5f));
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight}};
}

// How much red is in the glove, next to the sleeve's edge, at the worst place of either eye.
int RedInGlove(const std::vector<Pixel>& made, int edge) {
    int most = 0;
    for (const UINT eye : {0u, 1u}) {
        for (int at = edge + 1; at < edge + 12; ++at)
            most = std::max(most, static_cast<int>(bench::Channel(made[(kHeight / 2 * 2 + eye) * kEye + static_cast<UINT>(at)], 0)));
    }
    return most;
}

// The largest change from one column to the next, in the middle row of either eye.
int LargestStep(const std::vector<Pixel>& made) {
    int most = 0;
    for (UINT x = 1; x < kEye * 2; ++x) {
        if (x == kEye) continue;
        const auto* row = &made[kHeight / 2 * kEye * 2];
        most = std::max(most, std::abs(static_cast<int>(bench::Channel(row[x], 0)) - static_cast<int>(bench::Channel(row[x - 1], 0))));
    }
    return most;
}

// The square stands in `scene`, whole and alone. One pixel at its edge may be mixed.
void Is(const std::vector<Pixel>& made, const Scene& scene, const char* what) {
    int wrong = 0;
    for (int y = 0; y < static_cast<int>(kHeight); ++y) {
        for (int x = 0; x < static_cast<int>(kEye) * 2; ++x) {
            const int eye = x / static_cast<int>(kEye), at = x % static_cast<int>(kEye);
            const bool square = Inside(scene, eye, at, y);
            if (square ? !Inside(scene, eye, at, y, -2) : Inside(scene, eye, at, y, 2)) continue;
            const auto is = made[static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x)], wanted = square ? kRed : Wall(eye, at, y);
            for (unsigned c = 0; c < 3; ++c) {
                if (std::abs(static_cast<int>(bench::Channel(is, c)) - static_cast<int>(bench::Channel(wanted, c))) > 8) {
                    if (!wrong++) std::printf("eye %d, %d %d: %08x, not %08x\n", eye, at, y, is, wanted);
                    break;
                }
            }
        }
    }
    if (wrong) std::printf("%d pixels\n", wrong);
    Check(!wrong, what);
}

// What a pixel of an eye shows: its colour, how far away it is, and how far it came since the pair before, in pixels to the right (and down).
struct Spot {
    Pixel colour;
    float metres, came, sank = 0;
};
template <class Show>
Drawn Paint(bench::Gpu& gpu, const Show& show) {
    std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
    for (std::size_t i = 0; i < picture.size(); ++i) {
        const int eye = static_cast<int>(i / kEye % 2);
        const Spot spot = show(eye, static_cast<int>(i % kEye), static_cast<int>(i / kEye / 2));
        picture[i] = spot.colour;
        const float near_over = kNear / spot.metres;
        std::memcpy(&depth[i], &near_over, 4);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-spot.came / kEye / (eye ? -1.f : -.5f)) |
                    static_cast<Pixel>(DirectX::PackedVector::XMConvertFloatToHalf(-spot.sank / kHeight / .5f)) << 16;
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight}};
}
constexpr Spot kFloor{bench::Bytes(40, 60, 90, 255), kWall, 0};

// The square with a soft edge, as the game draws it: the pixels around it are half square and half wall.
Drawn Soft(bench::Gpu& gpu, const Scene& scene) {
    return Paint(gpu, [&](int eye, int x, int y) {
        if (Inside(scene, eye, x, y)) return Spot{kRed, kClose, static_cast<float>(scene.came[eye])};
        const Pixel wall = Wall(eye, x, y);
        return Spot{Inside(scene, eye, x, y, 1) ? (kRed >> 1 & 0x7f7f7f7f) + (wall >> 1 & 0x7f7f7f7f) : wall, kWall, 0};
    });
}

// An arm from `hand` to the right border and beyond it, one step lighter with each pixel along it.
constexpr int kArmCame = 36;
int OnArm(int hand, int at) { return 60 + at - hand; }
Drawn Arm(bench::Gpu& gpu, int hand, int came) {
    return Paint(gpu, [=](int, int at, int) {
        return at < hand ? kFloor : Spot{bench::Bytes(static_cast<unsigned>(OnArm(hand, at)), 20, 20, 255), 1, static_cast<float>(came)};
    });
}
int WorstOnArm(const std::vector<Pixel>& made, int hand) {
    int most = 0;
    for (std::size_t i = 0; i < made.size(); ++i) {
        const int at = static_cast<int>(i % kEye);
        if (at > hand + 1) most = std::max(most, std::abs(static_cast<int>(bench::Channel(made[i], 0)) - OnArm(hand, at)));
    }
    return most;
}

// A sleeve moves over a strap, five centimetres behind it. The sleeve's edge crosses the field diagonally.
// Both pictures are sharp. Each third of the motion is a whole number of pixels, six to the left and four up.
void AcrossStrap(bench::Gpu& gpu) {
    const auto layer = [](int x, int y, int step) {
        if (y + 4 * step >= 25 && std::abs(2 * x - y - 110 + 8 * step) <= 32) return 0u;
        return y >= 52 && x >= 72 && x < 116 ? 1u : 2u;
    };
    struct Case { double field; float strap; };
    const auto normal = render::FrameWarp::kMostField;
    for (const auto& test : {Case{1., .41f}, Case{normal, 4.f}, Case{normal, .41f}}) {
        const auto draw = [&](int step) {
            return Paint(gpu, [=](int, int x, int y) {
                switch (layer(x, y, step)) {
                case 0: return Spot{bench::Bytes(220, static_cast<unsigned>(36 + y + 4 * step), 20, 255), .36f, -18, -12};
                case 1: return Spot{bench::Bytes(20, 220, 20, 255), test.strap, 0};
                default: return Spot{bench::Bytes(20, 20, 220, 255), kWall, 0};
                }
            });
        };
        const auto before = draw(0), now = draw(3);
        unsigned lost = 0;
        for (int step : {1, 2}) {
            const auto picture = Between(gpu, before, now, 0, static_cast<float>(step) / 3, 0, test.field);
            unsigned wrong[3]{}, mixed = 0;
            for (int y = 4; y < static_cast<int>(kHeight) - 2; ++y) {
                for (int x = 4; x < static_cast<int>(kEye) - 4; ++x) {
                    const auto at = layer(x, y, step);
                    bool inside = true;
                    for (int j = -2; j <= 2 && inside; ++j) for (int i = -2; i <= 2; ++i)
                        if (layer(x + i, y + j, step) != at) inside = false;
                    if (!inside) continue;  // allow two pixels for the edge in the smaller field
                    for (UINT eye : {0u, 1u}) {
                        const auto colour = picture[(static_cast<std::size_t>(y) * 2 + eye) * kEye + static_cast<UINT>(x)];
                        const auto level = bench::Channel(colour, at);
                        if (level < 120) {
                            if (!eye && wrong[at] < 8) std::printf("lost layer %u at (%d,%d) to %08x\n", at, x, y, colour);
                            ++wrong[at];
                            ++lost;
                        } else if (level < 190) ++mixed;
                    }
                }
            }
            std::printf("crossing at %.2f, strap %.2f, %d/3: %u sleeve, %u strap and %u wall pixels lost, %u mixed\n",
                        test.field, test.strap, step, wrong[0], wrong[1], wrong[2], mixed);
        }
        Check(!lost, "the sleeve goes over the strap without taking any of it along");
    }
}

// A tube that goes right and turns: a strip along its left edge goes out of sight.
constexpr float kTube = 50, kTubeTurn = .5f, kTubeCame = 16;
Drawn Tube(bench::Gpu& gpu, float middle) {
    return Paint(gpu, [=](int, int at, int) {
        const float across = (static_cast<float>(at) + .5f - middle) / kTube;
        if (std::abs(across) >= 1) return kFloor;
        const float angle = std::asin(across);
        return Spot{kRed, 1.04f - .04f * std::cos(angle), kTubeCame + kTube * (across - std::sin(angle + kTubeTurn))};
    });
}
// How far the left edge of what is red is from `edge`, in the worst row of either eye.
int EdgeOff(const std::vector<Pixel>& made, int edge) {
    int most = 0;
    for (std::size_t row = 0; row < made.size(); row += kEye) {
        int at = 0;
        while (at < static_cast<int>(kEye) && bench::Channel(made[row + static_cast<std::size_t>(at)], 0) < 135) ++at;
        most = std::max(most, std::abs(at - edge));
    }
    return most;
}

// Leaves: light and dark every four pixels, 100 from the lightest to the darkest. They go an odd number of pixels, so half way they stand between pixels.
constexpr int kLeavesCame = 9;
Drawn Leaves(bench::Gpu& gpu, int at) {
    return Paint(gpu, [=](int, int x, int) {
        const auto light = static_cast<unsigned>(std::lround(120 + 50 * std::sin((x - at) * 1.5707963f + .7853982f)));
        return Spot{bench::Bytes(light, light, light, 255), kNearWall, kLeavesCame};
    });
}
// The least that is left of the 100, over any four pixels in a row away from the sides of the picture.
int LeavesLeft(const std::vector<Pixel>& made) {
    int least = 255;
    for (std::size_t i = 0; i < made.size(); ++i) {
        const auto at = i % kEye;
        if (at < 24 || at > kEye - 28) continue;
        int low = 255, high = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            const auto light = static_cast<int>(bench::Channel(made[i + k], 0));
            low = std::min(low, light), high = std::max(high, light);
        }
        least = std::min(least, high - low);
    }
    return least;
}

// Stripes of three pixels on what stands still, half a pixel further right in the pair before: the head went that far to the right.
constexpr float kHalfPixel = .5f * kNearWall / (kEye / 2);
Drawn Stripes(bench::Gpu& gpu, float at) {
    return Paint(gpu, [=](int, int x, int) {
        const auto light = static_cast<unsigned>(std::lround(120 + 60 * std::sin((static_cast<float>(x) - at) * 2.0943951f)));
        return Spot{bench::Bytes(light, light, light, 255), kNearWall, -.5f};
    });
}
// The least that is left of them, percent of what the newest picture has, away from the sides.
int StripesLeft(const std::vector<Pixel>& made, const std::vector<Pixel>& newest) {
    const auto range = [](const std::vector<Pixel>& in, std::size_t i) {
        const auto light = [&](std::size_t k) { return static_cast<int>(bench::Channel(in[i + k], 0)); };
        return std::max({light(0), light(1), light(2)}) - std::min({light(0), light(1), light(2)});
    };
    int least = 100;
    for (std::size_t i = 0; i < made.size(); ++i)
        if (i % kEye >= 8 && i % kEye <= kEye - 12) least = std::min(least, 100 * range(made, i) / range(newest, i));
    return least;
}

// A wall that the head comes closer to, a metre away in the pair before, all of one light.
constexpr float kCloser = .1f;
Drawn Wall(bench::Gpu& gpu, float metres, unsigned light) {
    return Paint(gpu, [=](int, int x, int) {
        return Spot{bench::Bytes(light, light, light, 255), metres, (static_cast<float>(x) + .5f - kEye / 2.f) * kCloser};
    });
}
// The least and the most light in the middle row, away from the sides.
std::array<int, 2> LightOf(const std::vector<Pixel>& made) {
    std::array<int, 2> light{255, 0};
    for (std::size_t x = 8; x < kEye - 8; ++x) {
        const auto is = static_cast<int>(bench::Channel(made[kHeight / 2 * kEye * 2 + x], 0));
        light = {std::min(light[0], is), std::max(light[1], is)};
    }
    return light;
}

// A twig in the wind: a dark line one pixel wide that leans to the right, before a light wall. It goes one pixel from pair
// to pair, so the wall behind it moves almost alike.
constexpr int kTwigCame = 1;
constexpr unsigned kDark = 20, kLight = 220;
int TwigAt(int at, int y) { return at + y / 3; }
Drawn Twig(bench::Gpu& gpu, int at) {
    return Paint(gpu, [=](int, int x, int y) {
        return x == TwigAt(at, y) ? Spot{bench::Bytes(kDark, kDark, kDark, 255), kNearWall, kTwigCame} : Spot{bench::Bytes(kLight, kLight, kLight, 255), kWall, 0};
    });
}
// In how many rows of both eyes less than a third of the twig is left at its place, a pixel more or less.
int TwigGaps(const std::vector<Pixel>& made, int at) {
    int gaps = 0;
    for (int row = 0; row < static_cast<int>(kHeight) * 2; ++row) {
        const int x = TwigAt(at, row / 2);
        unsigned least = 255;
        for (int k = -1; k <= 1; ++k) least = std::min(least, bench::Channel(made[static_cast<std::size_t>(row) * kEye + static_cast<std::size_t>(x + k)], 0));
        gaps += least > kLight - (kLight - kDark) / 3;
    }
    return gaps;
}

// Two fingers with a gap between them, in one fast motion before the wall: half way, neither picture shows the wall behind the gap,
// each has a finger there.
constexpr int kGap = 6, kFinger = 40, kGapCame = 40;
Drawn Fingers(bench::Gpu& gpu, int gap) {
    return Paint(gpu, [=](int, int x, int) {
        const bool finger = x >= gap - kFinger && x < gap + kGap + kFinger && (x < gap || x >= gap + kGap);
        return finger ? Spot{bench::Bytes(kDark, kDark, kDark, 255), kClose, kGapCame} : Spot{bench::Bytes(kLight, kLight, kLight, 255), kWall, 0};
    });
}
// The darkest place in the gap, a pixel off its sides.
int DarkInGap(const std::vector<Pixel>& made, int gap) {
    unsigned least = 255;
    for (std::size_t row = 0; row < std::size_t{kHeight} * 2; ++row) {
        for (int x = gap + 1; x < gap + kGap - 1; ++x) least = std::min(least, bench::Channel(made[row * kEye + static_cast<std::size_t>(x)], 0));
    }
    return static_cast<int>(least);
}

// Blades of grass thinner than a pixel, before a wall. Only the older pair has them in its depth, with a motion that no blade beside them
// has. Both pictures show the same light spot where they are, and other blades, dark ones, stand where they would go.
constexpr int kBladeCame = 5;
Drawn Blades(bench::Gpu& gpu, bool newest) {
    return Paint(gpu, [=](int, int x, int y) {
        const int row = y % 16, across = x % 12;
        const bool spot = across == 4 && row == 3, dark = row == 3 && across == 4 + kBladeCame;
        return Spot{spot ? bench::Bytes(kLight, kLight, kLight, 255) : dark ? bench::Bytes(kDark, kDark, kDark, 255) : bench::Bytes(100, 100, 100, 255),
                    dark || (spot && !newest) ? kClose : kWall, spot && !newest ? static_cast<float>(kBladeCame) : 0.f};
    });
}

// Three pairs in a row through the same passes, two pictures in each step, as the mod makes them. What a pair's first picture leaves behind
// for its second, and what one pair leaves for the next, changes nothing: each is what it would be alone.
void EachPictureAsIfAlone(bench::Gpu& gpu) {
    const std::array pairs{Draw(gpu, {{24, 102}, {16, -12}}), Draw(gpu, {{40, 90}, {16, -12}}), Draw(gpu, {{56, 78}, {16, -12}})};
    std::string error;
    const unsigned ranked = render::Ranks().given;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, 1);
    Must(warp && warp->RecordMotion(gpu.list.Get(), pairs[0].motion, Eyes(0, 0), nullptr, nullptr, error), "the first pair");
    Must(render::Ranks().given == ranked + 15 && !render::Ranks().refused, "a full card keeps the made picture and all that leads to it");
    int other = 0;
    for (std::size_t i = 1; i < pairs.size(); ++i) {
        auto *const before = pairs[i - 1].picture.Get(), *const newest = pairs[i].picture.Get();
        Must(warp->RecordMotion(gpu.list.Get(), pairs[i].motion, Eyes(0, 0), before, newest, error), "the next pair");
        for (const float part : {1 / 3.f, 2 / 3.f}) {
            Must(warp->RecordPicture(gpu.list.Get(), before, newest, part, error), "a picture on the way");
            gpu.Finish();
            const bool same = gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST) == Between(gpu, pairs[i - 1], pairs[i], 0, part);
            if (!same) std::printf("pair %zu at %.2f is another picture\n", i, part);
            other += !same;
        }
    }
    Check(!other, "each picture on the way is the one that it would be alone");
}

// A compute queue has no pixel shaders: the same passes must end in the same picture there.
void TheSameOnAComputeQueue(bench::Gpu& gpu) {
    const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_COMPUTE, 0, D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT};  // (software on a busy computer is slow)
    bench::ComPtr<ID3D12CommandQueue> queue;
    Must(SUCCEEDED(gpu.device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))), "a compute queue");
    const auto differ = [&](const Drawn& a, const Drawn& b, float way, float part, double most, std::array<float, 3> later, std::array<float, 3> came, const char* what) {
        const auto one = Between(gpu, a, b, way, part, 0, most, later, came), other = Between(gpu, a, b, way, part, 0, most, later, came, {}, queue.Get());
        int pixels = 0, largest = 0;
        for (std::size_t i = 0; i < one.size(); ++i) {
            int off = 0;
            for (int channel = 0; channel < 4; ++channel)
                off = std::max(off, std::abs(static_cast<int>(bench::Channel(one[i], channel)) - static_cast<int>(bench::Channel(other[i], channel))));
            pixels += off > 1, largest = std::max(largest, off);
        }
        std::printf("%s on a compute queue: %d pixels differ by more than 1, at most by %d\n", what, pixels, largest);
        Must(gpu.device->GetDeviceRemovedReason() == S_OK, "the software card is still there");
        Check(!pixels, "a compute queue makes the same picture");
    };
    const auto a = Draw(gpu, {{40, 90}, {16, -12}}), b = Draw(gpu, {{56, 78}, {16, -12}});
    differ(a, b, 0, .5f, 1, {}, {}, "a square half way");
    differ(a, b, .1f, 1.5f, .6, {.05f, 0, 0}, {.1f, 0, 0}, "a square past the pair, with a coarser field and a head on its way");
    differ(DarkSides(gpu, -10), DarkSides(gpu, -10), .25f, .5f, 1, {}, {}, "a wall past the side");
    differ(Sleeve(gpu, 50, 110), Sleeve(gpu, 50 + kSleeveCame, 110 + kGloveCame), 0, 1 / 3.f, 1, {}, {}, "a sleeve over a glove");
    // Waves of three pixels, across in one half and down in the other, that get stronger: how fine a place is decides how it is read.
    const auto waves = [&](int at) {
        return Paint(gpu, [=](int, int x, int y) {
            const int across = x < static_cast<int>(kEye) / 2 ? x - at : y;
            const auto light = static_cast<unsigned>(std::lround(120 + .5 * y * std::sin(across * 2.0943951)));
            return Spot{bench::Bytes(light, light, light, 255), kNearWall, kLeavesCame};
        });
    };
    differ(waves(0), waves(kLeavesCame), 0, .3f, 1, {}, {}, "waves between two pixels");
    const auto fit = [&](ID3D12CommandQueue* on) {
        bench::BarrierSpy spy(gpu, (on ? on : gpu.queue.Get())->GetDesc().Type);
        Between(gpu, a, b, 0, .5f, 0, 1, {}, {}, {}, on);
        return spy.FitCompute();
    };
    Check(fit(queue.Get()) && !fit(nullptr), "on it every texture is in a state that a compute list may name, and only there");
}

// The share that the game draws changes while the pairs run. The passes go on as long as their field stays as large.
void AnotherShare(bench::Gpu& gpu) {
    const auto full = Draw(gpu, {{40, 90}, {0, 0}}), less = Draw(gpu, {{40, 90}, {0, 0}}, 128, 80);
    std::string error;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, .6);
    const auto next = [&](const Drawn& pair) {
        return warp && warp->Fits(pair.motion) && warp->RecordMotion(gpu.list.Get(), pair.motion, Eyes(0, 0), nullptr, nullptr, error);
    };
    Must(next(full) && next(less) && warp->ready() && next(full) && warp->ready(), "a smaller share and back again leave the pairs known");
    auto few = less.motion;
    few.width = 90, few.height = 54;
    Check(!warp->Fits(few), "a share that needs a smaller field needs other passes");
    gpu.Finish();
}

// A pair in the corner of textures that a larger one was in before. The last texels of an eye have a motion that few beside them have, and get
// the camera's. With what the larger pair left just past them they would look like a thing that moves.
void PastThePair(bench::Gpu& gpu) {
    constexpr UINT kDrawn = 128, kHigh = 80;
    constexpr float kWent = 12;
    std::array<std::vector<Pixel>, 2> made;
    for (const bool left_over : {false, true}) {
        const auto pair = [&] {
            std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
            for (UINT i = 0; i < picture.size(); ++i) {
                const UINT x = i % (kEye * 2), y = i / (kEye * 2), light = 60 + (x * 7919 + y * 104729) % 97;
                const bool past = x >= 2 * kDrawn || y >= kHigh, last = !past && (x == 2 * kDrawn - 1 || y == kHigh - 1);
                picture[i] = bench::Bytes(light, light, light, 255);
                const float near_over = past && !left_over ? 0 : kNear / kWall;
                std::memcpy(&depth[i], &near_over, 4);
                motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(last || (past && left_over) ? kWent / kDrawn * (x < kDrawn ? 2.f : 1.f) : 0);
            }
            constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
            return Drawn{gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
                         {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared),
                          kDrawn, kHigh}};
        };
        const auto a = pair(), b = pair();
        auto eyes = Eyes(0, 0);
        for (auto& eye : eyes) eye.camera = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        std::string error;
        const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, 1);
        Must(warp && warp->RecordMotion(gpu.list.Get(), a.motion, eyes, nullptr, nullptr, error) &&
                 warp->RecordMotion(gpu.list.Get(), b.motion, eyes, a.picture.Get(), b.picture.Get(), error) &&
                 warp->RecordPicture(gpu.list.Get(), a.picture.Get(), b.picture.Get(), .5f, error), "a picture between two small pairs");
        gpu.Finish();
        made[left_over] = gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
    }
    Check(made[0] == made[1], "what a larger pair left past a smaller one counts for nothing");
}

// A dark disc of one colour with a light line in it, two metres away, before a light wall. Its vectors say that it was a fifth narrower in the
// pair before, or that it came `went` pixels to the right.
constexpr int kDisc = 52, kTall = 30;
Drawn Disc(bench::Gpu& gpu, int middle, int went) {
    return Paint(gpu, [&](int, int x, int y) {
        const double across = double(x - middle) / kDisc, up = double(y - static_cast<int>(kHeight) / 2) / kTall, out = std::hypot(across, up);
        if (out > 1) return Spot{bench::Bytes(150, 160, 200, 255), kWall, 0};
        const float came = went ? static_cast<float>(went) : .2f * static_cast<float>(x - middle);
        return Spot{std::abs(out - .6) < .05 ? bench::Bytes(90, 120, 130, 255) : bench::Bytes(20, 30, 50, 255), 2, came};
    });
}
std::vector<Pixel> BetweenDiscs(bench::Gpu& gpu, const Drawn& a, const Drawn& b) {
    auto eyes = Eyes(0, 0);
    for (auto& eye : eyes) eye.camera = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    std::string error;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, 1);
    Must(warp && warp->RecordMotion(gpu.list.Get(), a.motion, eyes, nullptr, nullptr, error) &&
             warp->RecordMotion(gpu.list.Get(), b.motion, eyes, a.picture.Get(), b.picture.Get(), error) &&
             warp->RecordPicture(gpu.list.Get(), a.picture.Get(), b.picture.Get(), .5f, error), "a picture between two pairs with a disc");
    gpu.Finish();
    auto picture = gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
    Trace(gpu, *warp, a, b, [&] { BetweenDiscs(gpu, a, b); });
    return picture;
}
void DiscThatStands(bench::Gpu& gpu) {
    constexpr int kAt = kEye / 2;
    const auto wrong = [&](const std::vector<Pixel>& made, const std::vector<Pixel>& should) {
        unsigned off = 0;
        for (std::size_t i = 0; i < made.size(); ++i) off += std::abs(static_cast<int>(bench::Channel(made[i], 1)) - static_cast<int>(bench::Channel(should[i], 1))) > 25;
        return off;
    };
    const auto a = Disc(gpu, kAt, 0), b = Disc(gpu, kAt, 0);
    const auto stands = BetweenDiscs(gpu, a, b);
    const auto off = wrong(stands, gpu.Read(b.picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST));
    const auto from = Disc(gpu, kAt, 12), to = Disc(gpu, kAt + 12, 12), half = Disc(gpu, kAt + 6, 12);
    const auto went = wrong(BetweenDiscs(gpu, from, to), gpu.Read(half.picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST));
    std::printf("a disc that stands: %u pixels wrong, one that moves: %u\n", off, went);
    Check(off <= 90, "a thing that both pictures show at one place stays there, whatever its vectors say");
    Check(went <= 200, "and one that moves goes its way");
}

#include "frame_warp_shadow.inl"
#include "frame_warp_across.inl"

// Something a metre away stands before a grainy ground, and the eye goes on 10 cm to the right: no picture shows the 8 pixels beside it. How
// many of a hundred of them differ from the one before them, as half of the ground's do.
int GrainBeside(bench::Gpu& gpu) {
    constexpr int kEnd = 60, kBare = 8;
    const auto show = [](int, int x, int y) {
        const unsigned grain = (static_cast<unsigned>(x * 73 + y * 151) * 2654435761u) >> 31;
        return x < kEnd ? Spot{kRed, kClose, 0} : Spot{bench::Bytes(60 + 80 * grain, 90, 60, 255), kWall, 0};
    };
    const auto made = Between(gpu, Paint(gpu, show), Paint(gpu, show), 0, 1, 0, 1, {.1f, 0, 0});
    int differ = 0, all = 0;
    for (UINT y = 8; y < kHeight - 8; ++y)
        for (UINT x = kEnd - kBare + 1; x < kEnd; ++x, ++all) differ += std::abs(static_cast<int>(bench::Channel(made[y * kEye * 2 + x], 0)) - static_cast<int>(bench::Channel(made[y * kEye * 2 + x - 1], 0))) > 20;
    return 100 * differ / all;
}

// The same with an edge that slants and waves, as a sleeve's does, before ground whose colour says which place of it is shown. Of a hundred pixels that
// it uncovers, how many have a place beside them, or below, that is not beside theirs on the ground: a dot, or the end of an invented patch.
int TornBeside(bench::Gpu& gpu, double most, std::array<float, 3> later) {
    const auto edge = [](int y) { return 70 - y / 4 + static_cast<int>(std::lround(5 * std::sin(.35 * y))); };
    const auto show = [&](int, int x, int y) {
        return x < edge(y) ? Spot{kRed, kClose, 0} : Spot{bench::Bytes(static_cast<unsigned>(40 + x), static_cast<unsigned>(50 + 2 * y), 200, 255), kWall, 0};
    };
    const auto made = Between(gpu, Paint(gpu, show), Paint(gpu, show), 0, 1, 0, most, later);
    const auto at = [&](int x, int y, unsigned c) { return static_cast<int>(bench::Channel(made[static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x)], c)); };
    int torn = 0, all = 0;
    for (int y = 12; y < static_cast<int>(kHeight) - 12; ++y)
        for (int x = edge(y) - 8; x < edge(y); ++x) {
            if (at(x, y, 2) < 190) continue;
            const auto away = [&](int right, int down) {
                return at(x + right, y + down, 2) > 190 && (std::abs(at(x + right, y + down, 0) - at(x, y, 0)) > 3 || std::abs(at(x + right, y + down, 1) - at(x, y, 1)) > 6);
            };
            ++all, torn += away(1, 0) || away(0, 1);
        }
    return all ? 100 * torn / all : 100;
}

// Leaves with the wall between them on the left and a trunk on the right went by a pixel since the pair before. Every fifth row of leaves is gone by
// now, and the trunk's colour is mixed into the first pixel beside it. The eye hardly went on: how many pixels of the pair's own picture are not as
// the game drew them.
int LeavesChanged(bench::Gpu& gpu) {
    constexpr int kTrunk = 80;
    constexpr Pixel wall = bench::Bytes(235, 235, 235, 255), mixed = bench::Bytes(235, 120, 120, 255);
    const auto show = [](int now) {
        return [=](int, int x, int y) {
            if (x >= kTrunk + now) return Spot{kRed, kClose, 1};
            if (x < kTrunk - 20 && (x + y) % 2 == now && (!now || y % 5)) return Spot{kRed, kClose, 1};
            return Spot{x == kTrunk + now - 1 ? mixed : wall, kWall, 0};
        };
    };
    const auto newest = show(1);
    const auto made = Between(gpu, Paint(gpu, show(0)), Paint(gpu, newest), 0, 1, 0, 1, {.0005f, 0, 0});
    int other = 0;
    for (UINT y = 8; y < kHeight - 8; ++y)
        for (UINT x = 8; x < kEye - 8; ++x) other += made[y * kEye * 2 + x] != newest(0, static_cast<int>(x), static_cast<int>(y)).colour;
    return other;
}

// Half a metre away in front of the wall, from the left side to the middle. A hand is at the left side and the chest to the right, so that the end is half
// way between them. The head went 2 cm to the right since the pair before and goes on by 10, all of him with it.
constexpr int kEnd = 60;
Body AcrossTheView(float walked) { return {{{{{-.5f, 0, -.5f}, {-.5f, 0, -.5f}}}, {.3f, 0, -.5f}, {0, 1, 0}, {.02f, 0, 0}}, {.1f, 0, 0}, walked}; }
// By how many pixels that end goes to the left, when what is there came by so many (at each pixel) and he walked too, or not.
template <class Came>
int EndWent(bench::Gpu& gpu, const Body& body, const Came& came, float part = 1, float came_before = NAN) {
    const auto show = [&](bool before) {
        return [&, before](int, int x, int) {
            return x < kEnd ? Spot{kRed, kClose / 2, before && came_before == came_before ? came_before : came(x)} : Spot{bench::Bytes(235, 235, 235, 255), kWall, -body.walked * 4};
        };
    };
    const auto made = Between(gpu, Paint(gpu, show(true)), Paint(gpu, show(false)), 0, part, 0, 1, {.1f, 0, 0}, {.02f, 0, 0}, body);
    const auto row = made.begin() + kHeight / 2 * kEye * 2;
    return kEnd - static_cast<int>(std::count(row, row + kEye, kRed));
}
// An arm there: what the head's 3.2 pixels leave of each place's way, and `wrong` beside it, now to one side and now to the other.
int SleeveWent(bench::Gpu& gpu, float walked, float wrong) {
    return EndWent(gpu, AcrossTheView(walked), [&](int x) { return -3.2f * (1 - std::clamp((x / 160.f - .1f) / .55f, 0.f, 1.f)) + (x / 4 % 2 ? wrong : -wrong); });
}
// The edge of his chest, mixed into two pixels of the wall behind it, while the eye goes on to the right and all of him with it: how many pixels of
// a row are not as the game drew them.
int EdgeOfChest(bench::Gpu& gpu) {
    const auto show = [&](int, int x, int) { return x < kEnd ? Spot{kRed, kClose / 2, 0} : Spot{x < kEnd + 2 ? bench::Bytes(235, 120, 120, 255) : bench::Bytes(235, 235, 235, 255), kWall, 0}; };
    const auto newest = Paint(gpu, show);
    const Body chest{{{{{-.3f, 1, -.5f}, {-.3f, 1, -.5f}}}, {-.3f, .2f, -.5f}, {0, 1, 0}, {.02f, 0, 0}}, {.1f, 0, 0}, .02f};
    const auto made = Between(gpu, Paint(gpu, show), newest, 0, 1, 0, 1, {.1f, 0, 0}, {.02f, 0, 0}, chest);
    int other = 0;
    for (int x = 0; x < static_cast<int>(kEye); ++x) other += made[static_cast<std::size_t>(kHeight / 2 * kEye * 2 + x)] != show(0, x, 0).colour;
    return other;
}

// The colour of a near thing is mixed into the first two pixels of the wall beside it, and the eye goes on to the right: how many pixels of a
// row are neither the one nor the other.
int MixedBeside(bench::Gpu& gpu) {
    constexpr Pixel wall = bench::Bytes(235, 235, 235, 255), mixed = bench::Bytes(235, 120, 120, 255);
    const auto show = [&](int, int x, int) { return x < kEnd ? Spot{kRed, kClose, 0} : Spot{x < kEnd + 2 ? mixed : wall, kWall, 0}; };
    const auto made = Between(gpu, Paint(gpu, show), Paint(gpu, show), 0, 1, 0, 1, {.1f, 0, 0});
    const auto row = made.begin() + kHeight / 2 * kEye * 2;
    return static_cast<int>(std::count_if(row, row + kEye, [](Pixel p) { return p != kRed && bench::Channel(p, 1) < 230; }));
}

// The same with the coarser field that the mod has, before a wall that goes on by itself: how many pixels of the edge's colour stay behind it.
int LeftBehind(bench::Gpu& gpu) {
    int left = 0;
    for (int end = kEnd; end < kEnd + 5; ++end) {
        const auto show = [&](int, int x, int) {
            return x < end ? Spot{kRed, kClose / 2, 0} : Spot{x == end ? bench::Bytes(235, 120, 120, 255) : bench::Bytes(235, 235, 235, 255), 5 * kClose, 0};
        };
        const auto made = Between(gpu, Paint(gpu, show), Paint(gpu, show), 0, 1, 0, .6, {.1f, 0, 0});
        const auto row = made.begin() + kHeight / 2 * kEye * 2;
        for (int x = end - 12; x < static_cast<int>(kEye); ++x) left += bench::Channel(row[x], 1) < 225;  // (the edge itself went 16 to the left)
    }
    return left;
}

// Ground a metre away whose pixels are all different, seen from `way` further to the right. How many are not, texel for texel, what the game drew
// `shift` pixels beside them.
int Resampled(bench::Gpu& gpu, float way, UINT shift) {
    const auto light = [](int x, int y) { return static_cast<unsigned>(60 + (x * 7919 + y * 104729) % 97); };
    const auto show = [&](int, int x, int y) { return Spot{bench::Bytes(light(x, y), light(x, y), light(x, y), 255), kClose, 0}; };
    const auto made = Between(gpu, Paint(gpu, show), Paint(gpu, show), 0, 1, 0, 1, {way, 0, 0});
    int other = 0;
    for (UINT y = 8; y < kHeight - 8; ++y)
        for (UINT x = 24; x < kEye - 24; ++x) other += bench::Channel(made[y * kEye * 2 + x], 0) != light(static_cast<int>(x + shift), static_cast<int>(y));
    return other;
}

// A sleeve a metre away and a strap behind it, `apart` pixels beside it. They came by so many pixels, so the picture before shows the white wall
// where they are now, and the eye goes on to the right: the sleeve goes further than the strap. How many pixels of a row are wall from the sleeve's
// left side to the strap's right side.
int WallBetween(bench::Gpu& gpu, int apart, int sleeve_came, int strap_came, float part, float way) {
    constexpr int kWide = 20;
    constexpr Pixel wall = bench::Bytes(235, 235, 235, 255), strap = bench::Bytes(20, 20, 230, 255);
    const auto show = [&](int end, int start) {
        return [=](int, int x, int) {
            if (x >= end - kWide && x < end) return Spot{kRed, kClose, static_cast<float>(sleeve_came)};
            return x >= start && x < start + kWide ? Spot{strap, 1.9f * kClose, static_cast<float>(strap_came)} : Spot{wall, kWall, 0};
        };
    };
    const auto made = Between(gpu, Paint(gpu, show(kEnd - sleeve_came, kEnd + apart - strap_came)), Paint(gpu, show(kEnd, kEnd + apart)), 0, part, 0, 1, {way, 0, 0});
    const auto row = made.begin() + kHeight / 2 * kEye * 2;
    const auto first = std::find(row, row + kEye, kRed), last = std::find(std::make_reverse_iterator(row + kEye), std::make_reverse_iterator(row), strap).base();
    Check(first < last, "the sleeve and the strap are there");
    return static_cast<int>(std::count(first, last, wall));
}

}  // namespace

int main() {
    bench::Gpu gpu;
    AcrossStrap(gpu);
    const int grain = GrainBeside(gpu);
    std::printf("of the ground that no picture shows, %d percent change to the next pixel\n", grain);
    Check(grain >= 20, "it is a piece of the ground beside it, not one place of it again and again");
    for (const double most : {1., .6}) {
        const int side = TornBeside(gpu, most, {.1f, 0, 0}), aslant = TornBeside(gpu, most, {.08f, .05f, 0});
        std::printf("of what a sleeve uncovers, %d and %d percent have a neighbour from elsewhere\n", side, aslant);
        Check(std::max(side, aslant) <= 16, "what a sleeve uncovers is one piece of the ground, without dots");
    }
    EachPictureAsIfAlone(gpu);
    AnotherShare(gpu);
    PastThePair(gpu);
    TheSameOnAComputeQueue(gpu);
    const Scene before{{40, 90}, {16, -12}}, newest{{56, 78}, {16, -12}};
    Is(Between(gpu, before, newest, 0, .5f), {{48, 84}, {}}, "half way, the square stands half way in each eye, and the wall behind it is whole");
    Is(Between(gpu, before, newest, 0, .25f), {{44, 87}, {}}, "a quarter of the way, it has gone a quarter");
    Is(Between(gpu, before, newest, 0, 1.5f), {{64, 72}, {}}, "half a pair beyond the newest, it has gone on as it went, and the wall is whole");
    const Scene quick_before{{20, 100}, {48, -48}}, quick{{68, 52}, {48, -48}};
    Is(Between(gpu, quick_before, quick, 0, 1.5f), {{80, 40}, {}}, "a quick thing goes on by 12 pixels at most, for nothing shows what is behind it");
    // One metre away and 45 degrees to the side is 80 pixels: 10 cm to the right move what stands still 8 pixels to the left.
    const Scene still_before{{60, 60}, {-8, -8}}, still{{52, 52}, {-8, -8}};
    Is(Between(gpu, still_before, still, .1f, .5f), still, "what stands still is where the newest eyes have it, however the head moved");
    // In the game the way of the head is no part of Eyes(), and his body goes with it: here his chest is above the square, his hands are over his head.
    const Body chest{{{{{-.1f, 1, -1}, {-.1f, 1, -1}}}, {-.1f, .2f, -1}, {0, 1, 0}, {.1f, 0, 0}}, {.05f, 0, 0}, .1f};
    const Body hand{{{{{-.075f, 0, -1}, {-.075f, 0, -1}}}, {.5f, .3f, -.3f}, {0, 1, 0}, {.1f, 0, 0}}, {.05f, 0, 0}, .1f};
    const auto gone_on = [&](const Scene& a, const Scene& b, float part, const Body& body = {}) {
        return Between(gpu, Draw(gpu, a), Draw(gpu, b), 0, part, 0, 1, {.05f, 0, 0}, {.1f, 0, 0}, body);
    };
    for (const float part : {.5f, 1.f}) {
        const int half = part < 1 ? 1 : 0;
        const auto at = [](int left) { return Scene{{left, left}, {}}; };
        Is(gone_on(still_before, still, part), at(48 + 4 * half), "the eye has gone on 5 cm to the right since: what is a metre away stands 4 pixels further left");
        Is(gone_on(at(60), at(60), part, chest), at(60), "his chest goes along with the head and stays before his eyes");
        Is(gone_on(at(60), at(60), part), at(56), "where nobody knows his body, all is moved as what stands");
        Is(gone_on(at(60), at(60), part, hand), at(56), "a hand stays where it is in the room, though it came along with the head until now");
    }
    const std::array even{SleeveWent(gpu, .02f, 0), SleeveWent(gpu, .02f, .4f), SleeveWent(gpu, .1f, 0), SleeveWent(gpu, .1f, .4f)};
    std::printf("the sleeve goes by %d pixels and by %d with uneven motion, by %d and %d while he walks\n", even[0], even[1], even[2], even[3]);
    Check(std::ranges::all_of(even, [&](int went) { return went == even[0]; }), "a sleeve goes as far as its place on the arm says, and does not tremble with its motion");
    Check(std::abs(even[0] - 8) <= 1, "half way between the hand and the chest it falls back by half");
    const int rail = EndWent(gpu, AcrossTheView(.02f), [](int) { return -3.2f; }), stone = EndWent(gpu, AcrossTheView(.1f), [](int) { return -16.f; });
    std::printf("a rail in its place goes by %d, and a wall by %d while he walks\n", rail, stone);
    Check(std::abs(rail - 16) <= 1, "what stands where the arm could be goes as what stands");
    Check(std::abs(stone - 16) <= 1, "and so does a wall beside the arm while he walks");
    const int blade = EndWent(gpu, AcrossTheView(.1f), [](int) { return -15.2f; }), swings = EndWent(gpu, AcrossTheView(.1f), [](int) { return -16.8f; });
    std::printf("a blade that sways goes by %d and %d\n", blade, swings);
    Check(std::abs(blade - 16) <= 1 && std::abs(swings - 16) <= 1, "and grass beside his legs, though it sways a little");
    const int begins = EndWent(gpu, AcrossTheView(.02f), [](int) { return -3.2f; }, .9f, 0.f);
    std::printf("a rail that the pair before took for him goes by %d\n", begins);
    Check(std::abs(begins - 16) <= 1, "what stands does so in both pairs once the newest says it, and is drawn once");
    // A crate on his shoulder, to half a metre beside him; and a box, whose near side is on the way from the hand that has it to his chest.
    const Body load{{{{{.3f, -1, -.5f}, {.3f, -1, -.5f}}}, {.3f, -.15f, -.5f}, {0, 1, 0}, {.02f, 0, 0}}, {.1f, 0, 0}, .1f};
    const Body box{{{{{-.3f, 0, -.5f}, {.1f, -1, -.3f}}}, {.1f, 0, -.3f}, {0, 1, 0}, {.02f, 0, 0}, {true, false}}, {.1f, 0, 0}, .1f};
    const int crate = EndWent(gpu, load, [](int) { return 0.f; }), held = EndWent(gpu, box, [](int) { return -3.2f; });
    std::printf("a crate on his shoulder goes by %d, and the near side of a box in his hand by %d\n", crate, held);
    Check(crate == 0, "what he has on his shoulder goes along with him as one");
    Check(std::abs(held - 16) <= 1, "and what he holds stays in the room as one, as the hand does");
    const int edge_off = EdgeOfChest(gpu);
    std::printf("of the edge of his chest %d pixels are not as the game drew them\n", edge_off);
    Check(!edge_off, "the edge of what goes along with him keeps its colour");
    const int leaves = LeavesChanged(gpu);
    std::printf("pixels of leaves that are not as the game drew them: %d\n", leaves);
    Check(!leaves, "the pair's own picture keeps its leaves as they are, and shows none of the pair before");
    const int stains = MixedBeside(gpu);
    std::printf("of the colour at the edge %d pixels are left\n", stains);
    Check(!stains, "the edge goes on without leaving its own colour behind, and what it uncovers is not filled with it");
    const int behind = LeftBehind(gpu);
    std::printf("and %d pixels of it are left behind with a coarser field\n", behind);
    Check(!behind, "nor is any of it left where the edge was, with the field that the mod has");
    const int little = Resampled(gpu, .003f, 0), pixel = Resampled(gpu, .01f, 1), near_two = Resampled(gpu, .028f, 2);
    std::printf("pixels that are not as the game drew them: %d, %d and %d\n", little, pixel, near_two);
    Check(!little && !pixel && !near_two, "the way of the eye takes the texels of the ground whole");
    const Scene beside{{kEye - kSquare, kEye - kSquare}, {}};
    const auto at_rim = Between(gpu, Draw(gpu, beside), Draw(gpu, beside), 0, 1, 0, 1, {.2f, 0, 0});
    int torn = 0;
    for (int eye = 0; eye < 2; ++eye)
        for (int at = 0; at < kSquare * kSquare; ++at) torn += at_rim[((kTop + at / kSquare) * 2 + eye) * kEye + kEye - kSquare + at % kSquare] != kRed;
    std::printf("of an arm that reaches past the side, %d pixels are torn off\n", torn);
    Check(torn == 0, "what reaches past the side that it goes away from stays whole up to there");
    const int crack = WallBetween(gpu, 0, 36, 36, 1, .2f), between = WallBetween(gpu, 0, 36, 36, .7f, .2f), open = WallBetween(gpu, 8, 36, 36, 1, .2f);
    std::printf("%d and %d pixels of wall between a sleeve and the strap that it touches, %d where they are 8 apart\n", crack, between, open);
    Check(crack == 0, "the way of the eye opens no crack between two things that touch");
    Check(between == 0, "nor in a picture before the pair, where the newest shows the wall in the gap");
    Check(open >= 10, "what is seen between two things that are apart stays");
    // 25 cm to the right move that wall 10 pixels to the left: the picture before does not reach the last 10 columns.
    const int step = LargestStep(Between(gpu, DarkSides(gpu, -10), DarkSides(gpu, -10), .25f, .5f));
    std::printf("largest step %d\n", step);
    Check(step <= 16, "no line shows where the picture before ends");
    std::string error;
    Check(!render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R32_FLOAT, kEye * 2, kHeight, error) && !error.empty(),
          "a picture of another kind is refused");
    const int red = RedInGlove(Between(gpu, Sleeve(gpu, 50, 110), Sleeve(gpu, 50 + kSleeveCame, 110 + kGloveCame), 0, .5f), 50 + kSleeveCame / 2);
    std::printf("red in the glove: %d\n", red);
    Check(red < 40, "the sleeve leaves nothing of itself on the glove that it is about to cover");
    const Scene stood{{40, 90}, {0, 0}};
    Is(Between(gpu, Soft(gpu, stood), Soft(gpu, newest), 0, .5f), {{48, 84}, {}}, "what stood still and starts leaves no outline where it stood");
    const int off = WorstOnArm(Between(gpu, Arm(gpu, 40, 0), Arm(gpu, 40 + kArmCame, kArmCame), 0, .5f), 40 + kArmCame / 2);
    std::printf("largest difference on the arm %d\n", off);
    Check(off <= 8, "an arm that starts and leaves the picture stays whole up to the border");
    const int edge = EdgeOff(Between(gpu, Tube(gpu, 70), Tube(gpu, 70 + kTubeCame), 0, .5f), static_cast<int>(70 + kTubeCame / 2 - kTube));
    std::printf("the tube's edge is off by %d\n", edge);
    Check(edge <= 1, "a tube that turns keeps its edge");
    // (the waves' tops fall on pixels in the pictures half way: 100 is all there is)
    const int left = LeavesLeft(Between(gpu, Leaves(gpu, 0), Leaves(gpu, kLeavesCame), 0, .5f));
    std::printf("left of the leaves' 100: %d\n", left);
    Check(left >= 93, "fine detail between pixels stays nearly as sharp as in the game's pictures");
    const auto stripes = Stripes(gpu, 0);
    const auto striped = Between(gpu, Stripes(gpu, .5f), stripes, kHalfPixel, .3333f);
    const int sharp = StripesLeft(striped, gpu.Read(stripes.picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST));
    std::printf("left of the stripes, percent: %d\n", sharp);
    Check(sharp >= 95, "what stands still is as sharp in a made picture as in the game's, or it beats 30 times a second");
    Is(Between(gpu, Draw(gpu, before), Draw(gpu, newest), 0, .5f, 0, .6), {{48, 84}, {}}, "a coarser field leaves the square at its place");
    Is(Between(gpu, Draw(gpu, before), Draw(gpu, newest, 128, 80), 0, .5f, 0, .6), {{48, 84}, {}}, "nor does a pair that the game drew into a smaller part");
    Is(Between(gpu, Draw(gpu, before, 128, 80), Draw(gpu, newest), 0, .5f, 0, .6), {{48, 84}, {}}, "or into a larger one");
    const int gaps = TwigGaps(Between(gpu, Twig(gpu, 40), Twig(gpu, 40 + kTwigCame), 0, .5f), 40);
    std::printf("the twig is missing in %d rows\n", gaps);
    Check(!gaps, "a twig one pixel wide stays whole");
    const auto grass = Blades(gpu, true);
    const auto still_grass = Between(gpu, Blades(gpu, false), grass, 0, .5f);
    int dots = 0;
    for (int y = 0; y < static_cast<int>(kHeight); ++y) for (int x = 0; x < static_cast<int>(kEye) * 2; ++x) {
        const int row = y % 16, across = x % static_cast<int>(kEye) % 12;
        const unsigned want = row == 3 && across == 4 ? kLight : row == 3 && across == 4 + kBladeCame ? kDark : 100;
        const unsigned got = bench::Channel(still_grass[static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x)], 0);
        dots += std::abs(static_cast<int>(got) - static_cast<int>(want)) > 40;
    }
    std::printf("dots in still grass: %d\n", dots);
    Check(!dots, "a blade that one frame alone hit leaves no dot where nothing moves");
    const auto light = LightOf(Between(gpu, Wall(gpu, 1, 100), Wall(gpu, 1 - kCloser, 200), 0, .5f, kCloser));
    std::printf("light on the wall %d to %d\n", light[0], light[1]);
    Check(light[0] >= 140 && light[1] <= 160, "a wall that the head comes closer to is taken from both pictures");
    const auto beyond = LightOf(Between(gpu, Wall(gpu, 1, 100), Wall(gpu, 1 - kCloser, 200), 0, 1.5f, kCloser));
    std::printf("light on the wall beyond the newest pair %d to %d\n", beyond[0], beyond[1]);
    Check(beyond[0] >= 196 && beyond[1] <= 204, "past the newest pair its picture alone counts");
    const int gap = DarkInGap(Between(gpu, Fingers(gpu, 50), Fingers(gpu, 50 + kGapCame), 0, .5f), 50 + kGapCame / 2);
    std::printf("the darkest place between the fingers %d\n", gap);
    Check(gap >= 180, "between two fingers is what lies behind them, also where neither picture shows it");
    for (const int came : {12, 24}) ShadeThatGoes(gpu, came);
    ShadowOnARide(gpu);
    crossing::CheckAcross(gpu);
    crossing::CheckAcross(gpu, .2f);
    Is(Between(gpu, Draw(gpu, before), Draw(gpu, newest), 0, .5f, 0, 1, {}, {}, {.dirty = true}), {{48, 84}, {}}, "whatever its new memory held, the first picture is right");
    DiscThatStands(gpu);
    return 0;
}
