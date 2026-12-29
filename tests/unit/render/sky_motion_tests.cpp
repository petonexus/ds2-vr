// The vectors that DLSS gets where the picture has no depth: the sky, and what is drawn over it without writing depth.
// Software D3D12. The numbers in pixels are those of the recorded inputs of the game (run S071). The game never
// clears or writes the sky's vectors: in three recorded frames in a row (S034) each kept its bits, or those of the
// solid that was there before, and every one that changed was right for its frame.
#include "render/sky_motion.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>

#include "region_bench.h"

namespace {

using bench::Check;
constexpr UINT kEye = 192, kHeight = 128, kGround = 104;  // solid from this line down
constexpr auto kRead = D3D12_RESOURCE_STATES(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

struct Move { float x = 0, y = 0; };
Move operator+(Move a, Move b) { return {a.x + b.x, a.y + b.y}; }
bool Near(Move a, Move b, float by) { return std::abs(a.x - b.x) <= by && std::abs(a.y - b.y) <= by; }

// The scales of the game's motion: the right eye's wide record counts twice the left's pixels.
Move Unit(int eye) { return {-(eye ? 1.f : 2.f) / kEye, 2.f / kHeight}; }
std::uint32_t Packed(Move pixels, int eye) {
    const auto unit = Unit(eye);
    using DirectX::PackedVector::XMConvertFloatToHalf;
    return XMConvertFloatToHalf(pixels.x * unit.x) | static_cast<std::uint32_t>(XMConvertFloatToHalf(pixels.y * unit.y)) << 16;
}
Move Pixels(std::uint32_t packed, int eye) {
    const auto unit = Unit(eye);
    using DirectX::PackedVector::XMConvertHalfToFloat;
    return {XMConvertHalfToFloat(packed & 0xffff) / unit.x, XMConvertHalfToFloat(packed >> 16) / unit.y};
}

// What the game gives for one pixel of one eye.
struct Given { bool solid = false; Move move; float depth = 0x1p-7f; };
using Scene = std::function<Given(int eye, int x, int y)>;
struct Eyes { std::array<std::vector<std::uint32_t>, 2> given, got; };

// The game's motion target, which lives from frame to frame.
class Target {
public:
    explicit Target(bench::Gpu& gpu)
        : gpu_(gpu), v_(gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_NONE, kRead)) {}

    // `way`: what the camera's own way adds to its move, for each unit of depth.
    // `back`: the frame before drew the other eye alone: the camera's move and own way since the last frame of the eye in `tile`, two frames ago.
    // `ahead`: how far it walked forwards in one of the two, and `beside`: `way` without what it walked.
    struct Back { Move camera, way; float ahead = 0; std::optional<Move> beside = {}; std::size_t tile = 0; bool alone = false, told = false; float reach = 0; };
    Eyes Frame(Move camera, const Scene& scene, bool follows = true, Move way = {}, std::optional<Back> back = {}) {
        std::vector<bench::Pixel> depth(2 * kEye * kHeight), motion(depth.size());
        Eyes eyes;
        for (UINT y = 0; y < kHeight; ++y) for (UINT x = 0; x < 2 * kEye; ++x) {
            const int eye = x >= kEye;
            const auto given = scene(eye, static_cast<int>(x % kEye), static_cast<int>(y));
            depth[y * 2 * kEye + x] = given.solid ? std::bit_cast<std::uint32_t>(given.depth) : 0;
            eyes.given[eye].push_back(motion[y * 2 * kEye + x] = Packed(given.move, eye));
        }
        const auto z = gpu_.Picture(DXGI_FORMAT_R32G8X24_TYPELESS, 2 * kEye, depth, kRead);
        const auto drawn = gpu_.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, motion, D3D12_RESOURCE_STATE_COPY_SOURCE);
        gpu_.Barrier(v_.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST);
        gpu_.list->CopyResource(v_.Get(), drawn.Get());
        gpu_.Barrier(v_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kRead);
        std::string why;
        const render::EyePlace right{kEye, kEye, kHeight};
        auto* tile = render::EyeInput(v_.Get(), right, why);
        bench::Must(tile != nullptr, why.c_str());
        render::EyeWarp warp{{}, {way.x, way.y, 0, 0, way.x, way.y, 0, 0}, ++frame_};
        for (int eye = 0; eye < 2; ++eye) {
            const std::array<float, 12> one{1, 0, camera.x, Unit(eye).x, 0, 1, camera.y, Unit(eye).y, 0, 0, 1, 0};
            std::copy(one.begin(), one.end(), warp.rows.begin() + 12 * eye);
        }
        warp.told = back ? back->told : told_;
        told_ = back && back->alone && !back->tile;
        if (back) {
            const auto beside = back->beside.value_or(way);
            warp.older = {back->tile, {1, 0, back->camera.x, 0, 0, 1, back->camera.y, 0, 0, 0, 1, 0}, {back->way.x, back->way.y, 2 * back->ahead, 0}, {beside.x, beside.y, 0, 0}, back->alone};
            warp.closer[4 * back->tile + 2] = back->ahead;
            warp.reach = back->reach;
        }
        std::vector<bench::ComPtr<ID3D12Resource>> replaced;
        bench::Must(render::RoomFor(v_.Get(), right, kept_, replaced) && replaced.empty(), "room for what is made from the pair later");
        auto* left = render::SkyMotion(gpu_.list.Get(), right, {tile, v_.Get(), kRead}, z.Get(), kRead, warp, follows, why, &kept_);
        bench::Must(left != nullptr, why.c_str());
        gpu_.Finish();
        for (int eye = 0; eye < 2; ++eye) {
            auto* from = eye ? tile : left;
            const auto all = gpu_.Read(from, render::kEyeInputState);
            const auto pitch = static_cast<std::size_t>(from->GetDesc().Width);
            for (UINT y = 0; y < kHeight; ++y) for (UINT x = 0; x < kEye; ++x) eyes.got[eye].push_back(all[y * pitch + x]);
        }
        bench::Must(gpu_.Read(v_.Get(), kRead) == motion && gpu_.Read(z.Get(), kRead) == depth, "the game's own pictures stay as they were");
        const auto both = gpu_.Read(kept_.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        bool same = gpu_.Read(kept_.depth.Get(), D3D12_RESOURCE_STATE_COMMON) == depth;
        for (UINT i = 0; i < both.size(); ++i) same &= both[i] == eyes.got[i / kEye % 2][i / (2 * kEye) * kEye + i % kEye];
        bench::Must(same, "the pair keeps the depth that the game gave and the motion that DLSS gets");
        const auto had = kept_;
        const bool less = render::RoomFor(v_.Get(), {kEye / 2, kEye / 2, kHeight / 2}, kept_, replaced) && replaced.empty();
        bench::Must(less && had.depth == kept_.depth && had.motion == kept_.motion && kept_.width == kEye / 2 && kept_.height == kHeight / 2,
                    "a pair drawn into a smaller part goes into the same textures");
        render::PairMotion apart;
        const auto wide = [&] { return apart.motion->GetDesc().Width; };
        const auto fits = [&](UINT eye) { return render::RoomFor(v_.Get(), {eye, eye, kHeight / 2}, apart, replaced); };
        bench::Must(fits(kEye / 4) && replaced.empty() && wide() == kEye / 2, "a share that stays takes no more memory than it needs");
        bench::Must(fits(kEye / 2) && replaced.size() == 2 && wide() == 2 * kEye && fits(kEye) && replaced.size() == 2,
                    "the first larger pair makes room for all that follow");
        return eyes;
    }

    // DLSS's picture of twice the size after the trails of the last frame are taken away. Both places are of one eye.
    std::vector<bench::Pixel> Clean(const std::function<bench::Pixel(int eye, int x, int y)>& drew,
                                    const std::function<bench::Pixel(int eye, int x, int y)>& made) {
        const auto fill = [](int scale, const auto& from) {
            const int wide = scale * static_cast<int>(kEye), high = scale * static_cast<int>(kHeight);
            std::vector<bench::Pixel> out;
            for (int y = 0; y < high; ++y) for (int x = 0; x < 2 * wide; ++x) out.push_back(from(x >= wide, x % wide, y));
            return out;
        };
        const auto colours = fill(1, drew);
        const auto colour = gpu_.Picture(DXGI_FORMAT_R11G11B10_FLOAT, 2 * kEye, colours, kRead);
        const auto picture = gpu_.Picture(DXGI_FORMAT_R11G11B10_FLOAT, 4 * kEye, fill(2, made), kRead, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        std::string why;
        bench::Must(render::CleanTrails(gpu_.list.Get(), v_.Get(), {colour.Get(), kRead}, {picture.Get(), kRead}, {kEye, kEye, kHeight},
                                        {2 * kEye, 2 * kEye, 2 * kHeight}, frame_, why), why.c_str());
        gpu_.Finish();
        bench::Must(gpu_.Read(colour.Get(), kRead) == colours, "what the game drew stays as it was");
        return gpu_.Read(picture.Get(), kRead);
    }

private:
    bench::Gpu& gpu_;
    bench::ComPtr<ID3D12Resource> v_;
    render::PairMotion kept_;
    std::uint32_t frame_ = 0;
    bool told_ = false;
};

// One eye alone, wider than half of the game's pictures: the sky in it follows the camera, a flake keeps its way, and beside it nothing is read.
void AnEyeWiderThanHalf(bench::Gpu& gpu) {
    constexpr float kOwn = 9;
    const auto v = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_NONE, kRead);
    render::PairMotion kept;
    std::uint32_t serial = 0;
    // Two frames of each width: the first has the sky alone, for a flake is known by what was there before it.
    for (const UINT step : {8u, 9u, 10u, 11u, 12u, 13u, 8u, 9u}) {
        const UINT width = kEye * (step / 2) / 4;
        const bool falling = step % 2;
        const Move camera{13.6f, 1.2f}, given{.58f, -.35f}, falls = camera + Move{2.5f, -kOwn};
        const auto pack = [&](Move move) {
            using namespace DirectX::PackedVector;
            return static_cast<std::uint32_t>(XMConvertFloatToHalf(move.x * -2 / static_cast<float>(width))) |
                   static_cast<std::uint32_t>(XMConvertFloatToHalf(move.y * 2 / kHeight)) << 16;
        };
        const auto solid = [](UINT y) { return y >= kGround; };
        const auto flake = [&](UINT x, UINT y) { return falling && !solid(y) && x % 24 < 3 && (y + 5) % 24 < 3; };
        std::vector<bench::Pixel> depth(2 * kEye * kHeight), motion(depth.size());
        for (UINT y = 0; y < kHeight; ++y) for (UINT x = 0; x < 2 * kEye; ++x) {
            const bool in = x < width;
            depth[y * 2 * kEye + x] = !in || solid(y) ? std::bit_cast<std::uint32_t>(0x1p-7f) : 0;
            motion[y * 2 * kEye + x] = pack(!in ? Move{50, 50} : solid(y) ? camera : flake(x, y) ? falls : given);
        }
        const auto z = gpu.Picture(DXGI_FORMAT_R32G8X24_TYPELESS, 2 * kEye, depth, kRead);
        const auto drawn = gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, motion, D3D12_RESOURCE_STATE_COPY_SOURCE);
        gpu.Barrier(v.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.list->CopyResource(v.Get(), drawn.Get());
        gpu.Barrier(v.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kRead);
        std::string why;
        auto* const tile = render::EyeInput(v.Get(), {kEye, kEye, kHeight}, why);  // of the tile that stands empty
        bench::Must(tile != nullptr, why.c_str());
        render::EyeWarp warp{{}, {}, ++serial};
        warp.single = true;
        const float x = -2 / static_cast<float>(width), y = 2.f / kHeight;
        const std::array<float, 12> one{1, 0, camera.x, x, 0, 1, camera.y, y, 0, 0, 1, 0};
        for (int eye = 0; eye < 2; ++eye) std::copy(one.begin(), one.end(), warp.rows.begin() + 12 * eye);
        std::vector<bench::ComPtr<ID3D12Resource>> replaced;
        const render::EyePlace eye{width, width, kHeight};
        bench::Must(render::RoomFor(v.Get(), eye, kept, replaced, true) && kept.width == width, "room for the eye alone");
        auto* const made = render::SkyMotion(gpu.list.Get(), eye, {tile, v.Get(), kRead}, z.Get(), kRead, warp, falling, why, &kept);
        bench::Must(made != nullptr, why.c_str());
        gpu.Finish();
        const auto all = gpu.Read(made, render::kEyeInputState), pair = gpu.Read(kept.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        const auto row = static_cast<UINT>(made->GetDesc().Width), kept_row = static_cast<UINT>(kept.motion->GetDesc().Width);
        unsigned wrong = 0, apart = 0;
        for (UINT py = 0; py < kHeight; ++py) for (UINT px = 0; px < width; ++px) {
            const auto got = all[py * row + px];
            const auto want = solid(py) ? camera : flake(px, py) ? falls : camera;
            const Move is{DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(got & 0xffff)) / x,
                          DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(got >> 16)) / y};
            wrong += !Near(is, want, .1f);
            apart += got != pair[py * kept_row + px];
        }
        std::printf("an eye of %u pixels in a half of %u: %u led elsewhere\n", width, kEye, wrong);
        Check(!wrong && !apart, "a wide eye alone has its movement, from side to side, and so does what is kept of it");
        bench::Must(gpu.Read(v.Get(), kRead) == motion, "the game's own picture stays as it was");
    }
}

// R11G11B10_FLOAT: one half in every channel, and a sixteenth.
constexpr bench::Pixel kBright = 14 << 6 | 14 << 17 | 14u << 27, kDark = 11 << 6 | 11 << 17 | 11u << 27;
constexpr Move kSkyGiven{.58f, -.35f};  // what lies in the sky for a long time: 0.4 to 1.0 pixels long, whatever the head does

// A frame that the game drew over a target where only the old sky was.
Eyes Through(bench::Gpu& gpu, Move camera, const Scene& scene) {
    Target target(gpu);
    target.Frame(camera, [](int, int, int) -> Given { return {false, kSkyGiven}; });
    return target.Frame(camera, scene);
}

// Every pixel of both eyes: `kept` is what has to leave with the bits it came with. The rest is the camera's move.
bool Is(const Eyes& eyes, Move camera, const std::function<bool(int eye, int x, int y)>& kept) {
    for (int eye = 0; eye < 2; ++eye) for (UINT i = 0; i < kEye * kHeight; ++i) {
        const int x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye);
        const bool right = kept(eye, x, y) ? eyes.got[eye][i] == eyes.given[eye][i] : Near(Pixels(eyes.got[eye][i], eye), camera, .05f);
        if (right) continue;
        const auto was = Pixels(eyes.given[eye][i], eye), now = Pixels(eyes.got[eye][i], eye);
        std::printf("eye %d pixel %d,%d: %.2f,%.2f became %.2f,%.2f\n", eye, x, y, was.x, was.y, now.x, now.y);
        return false;
    }
    return true;
}

bool Ground(int y) { return y >= static_cast<int>(kGround); }
// A flake every 24 pixels, `size` wide.
bool Flake(int x, int y, int size) { return !Ground(y) && x % 24 < size && (y + 5) % 24 < size; }

}  // namespace

int main() {
    {
        bench::Gpu wide;
        AnEyeWiderThanHalf(wide);
    }
    bench::Gpu gpu;
    // Head still, slow turn, and the fastest of the recorded turns.
    for (const auto camera : {Move{}, Move{.4f, -.3f}, Move{13.6f, 1.2f}, Move{-35, 8}}) {
        const auto scene = [&](int, int x, int y) -> Given {
            if (Ground(y)) return {true, camera + Move{.3f, .1f}};
            return {false, Flake(x, y, 3) ? camera + Move{2.5f, -9} : kSkyGiven};
        };
        Check(Is(Through(gpu, camera, scene), camera, [](int, int x, int y) { return Ground(y) || Flake(x, y, 3); }),
              "a flake over the sky keeps its own movement in both eyes, and the sky behind it follows the camera");
    }
    {
        const Move camera{13.6f, 1.2f};
        const auto haze = [&](int, int x, int y) -> Given {  // measured at the horizon: the camera's move with another jitter
            if (Ground(y)) return {true, camera};
            return {false, (x + y) % 3 ? camera + Move{(x & 1) ? 1.f : -1.f, (y & 1) ? 1.f : -1.f} : kSkyGiven};
        };
        Check(Is(Through(gpu, camera, haze), camera, [](int, int, int y) { return Ground(y); }),
              "haze that goes with the world gets the exact movement, as before");
    }
    {
        // Not recorded: the windshield of a turning truck has the movement of the cabin, and what shows through it is the sky.
        const Move camera{16, 2}, cabin{9, 0};
        const auto scene = [&](int, int x, int y) -> Given {
            if (Ground(y)) return {true, camera};
            return {false, Flake(x, y, 3) ? camera + Move{-7, -9} : cabin};
        };
        Check(Is(Through(gpu, camera, scene), camera, [](int, int x, int y) { return Ground(y) || Flake(x, y, 3); }),
              "a wide pane in front of the sky does not take the sky along, and the flakes in it stay");
    }
    {
        const auto large = [](int, int x, int y) { return x >= 60 && x < 124 && y >= 20 && y < 84; };
        const auto scene = [&](int eye, int x, int y) -> Given {
            if (Ground(y)) return {true, {}};
            return {false, large(eye, x, y) ? Move{6, -14} : kSkyGiven};
        };
        Check(Is(Through(gpu, {}, scene), {}, [&](int eye, int x, int y) { return Ground(y) || large(eye, x, y); }),
              "a flake close to the eye, 64 pixels wide, keeps its movement whole");
    }
    {
        const auto hole = [](int x, int y) { return x == 96 && y == 64; };
        const auto scene = [&](int, int x, int y) -> Given { return {!hole(x, y), {8, 8}}; };
        Check(Is(Through(gpu, {1, 0}, scene), {1, 0}, [&](int, int x, int y) { return !hole(x, y); }),
              "one pixel of sky between leaves has nothing to be compared with and follows the camera");
    }
    {
        const float none = std::numeric_limits<float>::quiet_NaN(), endless = std::numeric_limits<float>::infinity();
        const auto scene = [&](int, int x, int) -> Given { return {false, x % 40 == 7 ? Move{none, 0} : x % 40 == 27 ? Move{0, endless} : kSkyGiven}; };
        Check(Is(Through(gpu, {3, 0}, scene), {3, 0}, [](int, int, int) { return false; }), "a broken vector never reaches DLSS");
    }

    {
        // The eyes in turn: the frame before is the other eye's, 63 mm aside. This eye's own last picture is two frames old.
        const Move aside{-2, .5f}, way{-640, 0}, turned{5, -1}, walked{0, 24}, reached{3, -2};
        constexpr float kFar = 0x1p-7f, kArm = 0x1p-5f;
        const auto arm = [](int x, int y) { return x >= 40 && x < 90 && y >= 60; };
        const auto at = [](Move camera, Move own_way, float depth) { return camera + Move{own_way.x * depth, own_way.y * depth}; };
        const auto scene = [&](int, int x, int y) -> Given {
            if (arm(x, y)) return {true, at(aside, way, kArm) + reached, kArm};
            return Ground(y) ? Given{true, at(aside, way, kFar), kFar} : Given{false, kSkyGiven};
        };
        // It stands in the left tile alone, or in its own one beside the eye that was drawn in the frame before as well.
        for (const int tile : {0, 1}) {
            Target target(gpu);
            target.Frame(aside, [](int, int, int) -> Given { return {false, kSkyGiven}; });
            const auto eyes = target.Frame(aside, scene, true, way, Target::Back{turned, walked, 0, {}, static_cast<std::size_t>(tile)});
            int wrong = 0, moved = 0;
            for (UINT i = 0; i < kEye * kHeight; ++i) {
                const int x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye);
                const Move want = arm(x, y) ? at(turned, walked, kArm) + reached + reached : Ground(y) ? at(turned, walked, kFar) : turned;
                wrong += !Near(Pixels(eyes.got[tile][i], tile), want, .1f);
                moved += !Near(Pixels(eyes.got[1 - tile][i], 1 - tile), scene(0, x, y).solid ? scene(0, x, y).move : aside, .1f);
            }
            std::printf("two frames back in tile %d: %d pixels led elsewhere, and %d of the other eye\n", tile, wrong, moved);
            Check(!wrong, "with the eyes in turn each pixel leads to the same eye's last picture, and what moves by itself goes twice its way");
            Check(!moved, "and the eye beside it, which was drawn in the frame before, leads there");
        }
    }
    {
        // A hand never makes two steps of the same length. The frame before, which showed the other eye, tells its own, and where that eye did
        // not have the hand in its picture the rest of it does. A frame that keeps nothing leaves the last step to be taken twice.
        const Move aside{-2, .5f}, way{-640, 0}, first{-1.5f, .75f}, second{3, -2};
        constexpr float kArm = 0x1p-5f, kFar = 0x1p-7f;
        const auto given = [](Move camera, Move own_way, float depth, Move own) { return camera + Move{own_way.x * depth, own_way.y * depth} + own; };
        const Move back = given(aside, way, kArm, second);
        const auto arm = [](float x, float y) { return x >= 10 && x < 90 && y >= 60; };
        const auto scene = [&](Move camera, Move own_way, Move own, Move moved) {
            return [=](int, int x, int y) -> Given {
                if (arm(static_cast<float>(x) - moved.x, static_cast<float>(y) - moved.y)) return {true, given(camera, own_way, kArm, own), kArm};
                return Ground(y) ? Given{true, given(camera, own_way, kFar, {}), kFar} : Given{false, kSkyGiven};
            };
        };
        for (const bool told : {true, false}) for (const std::size_t tile : {0, 1}) {
            Target target(gpu);
            target.Frame({}, [](int, int, int) -> Given { return {false, kSkyGiven}; });
            target.Frame({2, -.5f}, scene({2, -.5f}, {640, 0}, first, back), true, {640, 0}, Target::Back{{}, {}, 0, {}, 0, true});
            const auto eyes = target.Frame(aside, scene(aside, way, second, {}), true, way, Target::Back{{}, {}, 0, {}, tile, !tile, told});
            int wrong = 0, ground = 0;
            for (UINT i = 0; i < kEye * kHeight; ++i) {
                const int x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye);
                const auto got = Pixels(eyes.got[tile][i], static_cast<int>(tile));
                if (arm(static_cast<float>(x), static_cast<float>(y))) wrong += !Near(got, second + (told ? first : second), .1f);
                else if (Ground(y)) ground += !Near(got, {}, .1f);
            }
            std::printf("a hand of two steps, told %d, tile %zu: %d pixels of it and %d of the ground led elsewhere\n", told, tile, wrong, ground);
            Check(!wrong, told ? "a hand goes the sum of its last two steps, at the edge of the picture too" : "and its last step twice when the frame before kept nothing");
            Check(!ground, "and what stands still stays where it is");
        }
    }
    {
        // Each eye has a field of its own, so from one to the other everything goes a quarter of the picture aside. The game writes that in halves,
        // whose steps are a sixth of a pixel at 1434 across: none of it may stay in the way to the eye's own last picture.
        const Move aside{-46.6f, .5f}, turned{5, -1};
        const auto depth = [](int x, int y) { return 0x1p-7f * (1 + .01f * static_cast<float>(x) + .003f * static_cast<float>(y)); };
        const auto scene = [&](Move camera, Move way) { return [=](int, int x, int y) -> Given {
            const float far_ = depth(x, y);
            return {true, camera + Move{way.x * far_, way.y * far_}, far_};
        }; };
        for (const bool told : {true, false}) {
            Target target(gpu);
            target.Frame({}, [](int, int, int) -> Given { return {false, kSkyGiven}; });
            target.Frame({-aside.x, 0}, scene({-aside.x, 0}, {64, 0}), true, {64, 0}, Target::Back{{}, {}, 0, {}, 0, true});
            const auto eyes = target.Frame(aside, scene(aside, {-64, 0}), true, {-64, 0}, Target::Back{turned, {}, 0, {}, 0, true, told});
            float most = 0;
            for (UINT i = 0; i < kEye * kHeight; ++i) {
                const auto got = Pixels(eyes.got[0][i], 0);
                most = std::max({most, std::abs(got.x - turned.x), std::abs(got.y - turned.y)});
            }
            std::printf("fields of their own, told %d: what stands still is led up to %.4f of %u pixels off\n", told, most, kEye);
            Check(most < .003f, "what stands still leads to the same eye's last picture as exactly as DLSS can be told");
        }
    }
    {
        // A glove that goes six tenths of such a step a frame, before ground that stands still. At one pixel that is nothing, and over nine places it is seen.
        const Move aside{-30, .5f}, turned{5, -1}, way{-150, 0}, slow{.6f * kEye / 2 * 0x1p-12f, 0};
        const auto glove = [](int x, int y) { return x >= 40 && x < 150 && y >= 30 && y < 100; };
        Move goes = slow;
        const auto scene = [&](int, int x, int y) -> Given {
            const float far_ = glove(x, y) ? 0x1p-5f * (1 + .002f * static_cast<float>(x) + .0007f * static_cast<float>(y)) : 0x1p-7f * (1 + .004f * static_cast<float>(x));  // all of it farther than the reach
            return {true, aside + Move{way.x * far_, 0} + (glove(x, y) ? goes : Move{}), far_};
        };
        const auto off = [&](float reach) {
            Target target(gpu);
            target.Frame({}, [](int, int, int) -> Given { return {false, kSkyGiven}; });
            const auto eyes = target.Frame(aside, scene, true, way, Target::Back{turned, {}, 0, {}, 0, true, false, reach});
            double hand = 0, ground = 0;
            for (UINT i = 0; i < kEye * kHeight; ++i) {
                const bool is = glove(static_cast<int>(i % kEye), static_cast<int>(i / kEye));
                const double by = std::abs(Pixels(eyes.got[0][i], 0).x - turned.x - (is ? 2 * goes.x : 0));
                if (is) hand += by / (110 * 70); else ground = std::max(ground, by);
            }
            std::printf("a slow glove, reach %.3f: led %.4f pixels off, by %.4f that it goes; the ground up to %.4f\n", reach, hand, 2 * goes.x, ground);
            Check(ground < .003, "what stands still is led as before");
            return hand / (2 * slow.x);
        };
        Check(off(0) > .7, "as until R41 a slow glove is led as if it stood still");
        Check(off(0x1p-6f) < .3, "over nine places its way is seen");
        goes = {};
        Check(off(0x1p-6f) < .15, "and one that rests is led nearly as one that stands still");
    }
    {
        // The same while the player walks forwards. The ground comes closer and passes. His sleeve stays before his eyes: of what the game
        // gives for it all but the step from the other eye is its own.
        const Move aside{-640, 0}, reached{3, -2};
        constexpr float kFar = 0x1p-7f, kArm = 0x1p-5f, kAhead = 4;
        const auto arm = [](int x, int y) { return x >= 40 && x < 90 && y >= 60; };
        const auto passed = [](int x, int y, Move step, float ahead, float depth) {
            const float px = x + .5f, py = y + .5f, w = 1 + ahead * depth;
            return Move{(px + step.x * depth) / w - px, (py + step.y * depth) / w - py};
        };
        const auto scene = [&](int, int x, int y) -> Given {
            if (arm(x, y)) return {true, passed(x, y, aside, 0, kArm) + reached, kArm};
            return Ground(y) ? Given{true, passed(x, y, aside, kAhead, kFar), kFar} : Given{false, kSkyGiven};
        };
        Target target(gpu);
        target.Frame({}, [](int, int, int) -> Given { return {false, kSkyGiven}; });
        const auto eyes = target.Frame({}, scene, true, aside, Target::Back{{}, {}, kAhead, aside});
        int sleeve = 0, ground = 0;
        for (UINT i = 0; i < kEye * kHeight; ++i) {
            const int x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye);
            const auto got = Pixels(eyes.got[0][i], 0);
            if (arm(x, y)) sleeve += !Near(got, reached + reached, .1f);
            else if (Ground(y)) ground += !Near(got, passed(x, y, {}, 2 * kAhead, kFar), .1f);
        }
        std::printf("walking: %d pixels of the sleeve and %d of the ground led elsewhere\n", sleeve, ground);
        Check(!sleeve && !ground, "a sleeve goes with the player who walks, and the ground passes him");
    }
    {
        // The game kept the other eye's motion, but it described a different step
        // of the board. The sleeve also swings and needs BOTH of its own steps.
        constexpr Move first{-1.5f, .75f}, second{2, -1}, aside{-640, 0};
        constexpr float kArm = 0x1p-5f, kAhead = 4;
        const auto arm = [](Move separation, Move swing) {
            return [=](int, int, int) -> Given { return {true, Move{separation.x * kArm, 0} + swing, kArm}; };
        };
        Target target(gpu);
        target.Frame({}, arm(aside, {}));
        const Move other{-aside.x, 0};
        target.Frame({}, arm(other, first), true, other, Target::Back{{}, {}, kAhead, other, 0, true});
        const auto eyes = target.Frame({}, arm(aside, second), true, aside, Target::Back{{}, {}, kAhead, aside, 0, true, true});
        int wrong = 0;
        for (UINT i = kEye * 60; i < kEye * kHeight; ++i)
            wrong += !Near(Pixels(eyes.got[0][i], 0), first + second, .1f);
        std::printf("moving sleeve with history: %d pixels led elsewhere\n", wrong);
        Check(!wrong, "a moving sleeve keeps its last two steps relative to the board");
    }
    {
        // Looking back on a moving board. The ground is in view in both older pictures.
        // A stationary object where his sleeve is now would have been behind the older
        // camera. The actual sleeve went with him and was visible to both eyes.
        constexpr float kArm = 0x1p-5f, kFar = 0x1p-7f, kAhead = -16;
        constexpr Move aside{640, 0};
        const auto sleeve = [](int x, int y) { return x >= 40 && x < 90 && y >= 60; };
        const auto past = [](int x, int y, float shift, float steps) {
            const float px = x + .5f, py = y + .5f, w = 1 + steps * kAhead * kFar;
            return Move{(px + shift * kFar) / w - px, py / w - py};
        };
        const auto scene = [&](int, int x, int y) -> Given {
            if (sleeve(x, y)) return {true, {aside.x * kArm, 0}, kArm};
            return {true, past(x, y, aside.x, 1), kFar};
        };
        Target target(gpu);
        target.Frame({}, scene);
        const auto eyes = target.Frame({}, scene, true, aside, Target::Back{{}, {}, kAhead, aside});
        int wrong = 0, ground = 0;
        for (UINT i = 0; i < kEye * kHeight; ++i) {
            const int x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye);
            const auto got = Pixels(eyes.got[0][i], 0);
            if (sleeve(x, y)) wrong += !Near(got, {}, .1f);
            else ground += !Near(got, past(x, y, 0, 2), .1f);
        }
        std::printf("looking back: %d sleeve pixels and %d ground pixels led elsewhere\n", wrong, ground);
        Check(!wrong && !ground, "the other eye's disparity never becomes the sleeve's own motion on a ride");
    }
    {
        // Looking back as a near wall recedes. The last projection is good,
        // but the earlier one can hit the 1/4 cutoff or pass behind the eye.
        // Only the lower half moves with the rider. The wall above it has
        // the same depth, and the game gives its exact one-frame motion.
        constexpr float depth = .125f, cx = kEye / 2.f, cy = kHeight / 2.f;
        for (int tile : {0, 1}) for (float ahead : {-2.5f, -3.f, -3.5f, -4.f}) {
            const Move aside{tile ? 128.f : -128.f, 0};
            const Move travel{cx * ahead, cy * ahead}, way = travel + aside, both = travel + travel;
            const auto past = [&](int x, int y, Move shift, float steps) {
                const float px = x + .5f, py = y + .5f, w = 1 + steps * ahead * depth;
                return Move{(px + shift.x * depth) / w - px, (py + shift.y * depth) / w - py};
            };
            const auto scene = [&](int, int x, int y) -> Given {
                if (y >= static_cast<int>(kHeight / 2)) return {true, {aside.x * depth, 0}, depth};
                return {true, past(x, y, way, 1), depth};
            };
            Target target(gpu);
            target.Frame({}, scene);
            const auto eyes = target.Frame({}, scene, true, way, Target::Back{{}, both, ahead, aside, static_cast<std::size_t>(tile)});
            int sleeve = 0, wall = 0, other = 0;
            const bool visible = 1 + 2 * ahead * depth > .25f;
            for (int y = 57; y < 71; ++y) for (int x = 88; x < 104; ++x) {
                const auto i = static_cast<std::size_t>(y) * kEye + x;
                const auto got = Pixels(eyes.got[tile][i], tile);
                if (y >= static_cast<int>(kHeight / 2)) sleeve += !Near(got, {}, .1f);
                else if (visible) wall += !Near(got, past(x, y, both, 2), .1f);
                else wall += eyes.got[tile][i] != eyes.given[tile][i];
                other += eyes.got[1 - tile][i] != eyes.given[1 - tile][i];
            }
            std::printf("receding wall tile %d older z %.3f: %d wall, %d sleeve, %d other wrong\n",
                        tile, 1 + 2 * ahead * depth, wall, sleeve, other);
            Check(!sleeve && !other, "a sleeve keeps its own motion, and the other tile stays untouched");
            Check(!wall, "a missing older projection alone cannot turn a receding wall into part of the rider");
        }
    }
    {
        // Three draws of alternating eyes. One lateral step, then a stop. On
        // the final interval the two surfaces at the same depth have exactly
        // the same disparity. Only the first interval says which one moved.
        constexpr float depth = 0x1p-5f;
        constexpr Move right{576, 0}, left{-576, 0}, travel{192, 0};
        const auto scene = [](Move disparity, Move walk) {
            return [=](int, int, int y) -> Given {
                const bool wall = y >= static_cast<int>(kHeight / 2);
                return {true, {(disparity.x + (wall ? walk.x : 0.f)) * depth, 0}, depth};
            };
        };
        Target target(gpu);
        target.Frame({}, scene(left, {}));
        target.Frame({}, scene(right, travel), true, right + travel, Target::Back{{}, travel, 0, right, 0, true});
        const auto eyes = target.Frame({}, scene(left, {}), true, left, Target::Back{{}, travel, 0, left, 0, true, true});
        int sleeve = 0, wall = 0;
        for (UINT y = 0; y < kHeight; ++y) for (UINT x = 24; x < kEye - 24; ++x) {
            const auto got = Pixels(eyes.got[0][y * kEye + x], 0);
            if (y < kHeight / 2) sleeve += !Near(got, {}, .1f);
            else wall += !Near(got, {travel.x * depth, 0}, .1f);
        }
        std::printf("lateral stop: %d sleeve pixels and %d wall pixels led elsewhere\n", sleeve, wall);
        Check(!sleeve && !wall, "a stop keeps the last step of the wall off the passenger's sleeve");
    }
    {
        // Near a lateral stop the two candidate motions can still round to the SAME
        // half even when over 1/32 px apart. At 192 pixels, 48.03125 and
        // 48.06640625 both encode 48.046875. A full-sized eye has larger steps.
        // Reverse which surface is closer to the packed value. The previous
        // interval's mark must decide both times, for either direction of travel.
        constexpr float depth = 0x1p-5f;
        for (float sign : {-1.f, 1.f}) for (bool wall_nearer : {false, true}) {
            const Move left{sign * (wall_nearer ? 1538.125f : 1537.f), 0}, right{-left.x, 0};
            const Move residual{sign * (wall_nearer ? -1.125f : 1.125f), 0};
            const Move first{sign * (wall_nearer ? -192.f : 192.f), 0}, total = first + residual;
            const auto scene = [](Move disparity, Move walk) {
                return [=](int, int, int y) -> Given {
                    return {true, {(disparity.x + (y >= static_cast<int>(kHeight / 2) ? walk.x : 0.f)) * depth, 0}, depth};
                };
            };
            Check(Packed({left.x * depth, 0}, 0) == Packed({(left.x + residual.x) * depth, 0}, 0),
                  "both candidates occupy the same half");
            Target target(gpu);
            target.Frame({}, scene(left, {}));
            target.Frame({}, scene(right, first), true, right + first, Target::Back{{}, first, 0, right, 0, true, false, depth});
            const auto eyes = target.Frame({}, scene(left, residual), true, left + residual, Target::Back{{}, total, 0, left, 0, true, true, depth});
            int sleeve = 0, wall = 0;
            for (UINT y = 8; y < kHeight - 8; ++y) for (UINT x = 56; x < kEye - 56; ++x) {
                const auto got = Pixels(eyes.got[0][y * kEye + x], 0);
                if (y + 8 < kHeight / 2) sleeve += !Near(got, {}, .1f);
                if (y >= kHeight / 2 + 8) wall += !Near(got, {total.x * depth, 0}, .1f);
            }
            std::printf("subpixel stop %+.0f wall nearer %d: %d sleeve and %d wall pixels led elsewhere\n",
                        sign, wall_nearer, sleeve, wall);
            Check(!sleeve && !wall, "half precision must not swap the wall and sleeve at a near stop");
        }
    }
    {
        // On the first stereo pair after a single eye, only X distinguishes
        // the rider from the wall. Both X predictions round to one half.
        // The hand rises independently on Y in this last interval alone.
        constexpr float depth = 0x1p-5f, lift = .5f;
        bool correct = true;
        for (const int tile : {0, 1}) for (const float sign : {-1.f, 1.f}) {
            const Move last{sign * 1538.125f, 0}, other{-last.x, 0};
            const Move walk{-sign * 192.f, 0}, brake{-sign * 1.125f, 0};
            const auto row = [](Move disparity, Move travel, float up) {
                return [=](int, int, int y) -> Given {
                    const bool sleeve = y < static_cast<int>(kHeight / 2);
                    return {true, {(disparity.x + (sleeve ? 0.f : travel.x)) * depth, sleeve ? up : 0.f}, depth};
                };
            };
            Check(Packed({last.x * depth, lift}, tile) == Packed({(last.x + brake.x) * depth, lift}, tile),
                  "the same rise and two horizontal displacements encode one motion vector");
            Target target(gpu);
            target.Frame({}, row(last, {}, 0));
            target.Frame({}, row(other, walk, 0), true, other + walk, Target::Back{{}, walk, 0, other, 0, true, false, depth});
            const auto rises = row(last, brake, lift);
            const auto stereo = [&](int eye, int x, int y) -> Given {
                return eye == tile ? rises(eye, x, y) : Given{true, {}, depth};
            };
            const auto eyes = target.Frame({}, stereo, true, last + brake,
                Target::Back{{}, walk + brake, 0, last, static_cast<std::size_t>(tile), false, true, depth});
            int arm = 0, ground = 0, changed = 0;
            for (UINT y = 8; y < kHeight - 8; ++y) for (UINT x = 56; x < kEye - 56; ++x) {
                const auto i = y * kEye + x;
                const auto got = Pixels(eyes.got[tile][i], tile);
                if (y + 8 < kHeight / 2) arm += !Near(got, {0, lift}, .1f);
                if (y >= kHeight / 2 + 8) ground += !Near(got, {(walk.x + brake.x) * depth, 0}, .1f);
                changed += eyes.got[1 - tile][i] != eyes.given[1 - tile][i];
            }
            std::printf("stereo return after lateral stop %+.0f, tile %d: %d arm, %d ground, %d other eye errors\n",
                        sign, tile, arm, ground, changed);
            correct = correct && !arm && !ground && !changed;
        }
        Check(correct, "a vertical lift preserves the horizontal reference on the returning eye");
    }
    {
        // An eye drawn alone keeps rider steps in the unused right tile. On
        // resuming both eyes a turn can lose the two-frame transform while
        // the last frame is still recent. Only the left tile has trails.
        constexpr float depth = 0x1p-5f;
        constexpr Move disparity{576, 0}, travel{192, 0};
        const auto wall = [](int, int, int) -> Given { return {true, {}, depth}; };
        const auto flake = [](int x, int y) { return x >= 60 && x < 63 && y >= 42 && y < 44; };
        const auto single = [&](int, int x, int y) -> Given {
            if (flake(x, y)) return {true, {7, -9}, depth};
            return {true, {(disparity.x + (y < 80 ? travel.x : 0.f)) * depth, 0}, depth};
        };
        Target target(gpu);
        target.Frame({}, wall);
        target.Frame({}, single, true, disparity + travel, Target::Back{{}, travel, 0, disparity, 0, true});
        // No Back: the camera is known for one frame but not two.
        target.Frame({}, wall);
        const auto line = [](int x, int y) { return x == 191 && y >= 182 && y < 230; };
        const auto shown = target.Clean([](int, int, int) { return kBright; },
                                        [&](int eye, int x, int y) { return (line(x, y) || (!eye && flake(x / 2, y / 2))) ? kDark : kBright; });
        unsigned changed[2]{}, removed = 0;
        for (int eye = 0; eye < 2; ++eye)
            for (int y = 0; y < 2 * static_cast<int>(kHeight); ++y) for (int x = 0; x < 2 * static_cast<int>(kEye); ++x) {
                const auto got = shown[y * 4 * kEye + eye * 2 * kEye + x];
                if (line(x, y)) changed[eye] += got != kDark;
                if (!eye && flake(x / 2, y / 2)) removed += got != kDark;
            }
        std::printf("stereo return: left trail removed %u/24, fine line lost left %u/48 right %u/48\n",
                    removed, changed[0], changed[1]);
        Check(removed == 24 && !changed[0], "the drawn eye keeps its real trail marks across a lost two-frame transform");
        Check(!changed[1], "a rider step in the unused tile must never erase detail from the returning eye");
    }
    {
        // A head that turns, slows down and stops. Leaves and hills leave their old vectors where the sky comes out.
        Target target(gpu);
        const auto leaves = [](int x, int y) { return (x / 5 + y / 7) % 2 == 0; };
        target.Frame({20, 3}, [&](int, int, int y) -> Given { return {true, y % 9 ? Move{20, 3} : Move{26, 4}}; });
        for (const auto camera : {Move{17, 2}, Move{4, 0}, Move{}, Move{}, Move{-12, 0}}) {
            const auto left_behind = [&](int, int x, int y) -> Given {
                if (Ground(y)) return {true, camera};
                return {false, leaves(x, y) ? Move{20, 3} : Move{26, 4}};
            };
            target.Frame(camera, left_behind);
            Check(Is(target.Frame(camera, left_behind), camera, [](int, int, int y) { return Ground(y); }),
                  "what was left behind in the sky never reaches DLSS, however long it lies there");
        }
    }
    {
        Target target(gpu);
        const auto old = [](int, int, int) -> Given { return {false, kSkyGiven}; };
        const auto scene = [](int, int x, int y) -> Given { return {false, Flake(x, y, 3) ? Move{2, -9} : kSkyGiven}; };
        const auto none = [](int, int, int) { return false; };
        Check(Is(target.Frame({}, scene), {}, none), "the first frame cannot tell old from new and follows the camera");
        target.Frame({}, old);
        Check(Is(target.Frame({}, scene, false), {}, none), "neither can the first one after a pause or another size");
        target.Frame({}, old);
        Check(Is(target.Frame({}, scene), {}, [](int, int x, int y) { return Flake(x, y, 3); }), "the next one can");
    }

    // The trail. DLSS is played by a picture that shows a dark copy wherever a flake was in the last three frames, and a
    // tower that is so thin that this frame's own drawing misses it. The copies go, and everything else keeps its bits.
    for (const auto& [camera, way] : {std::pair{Move{}, Move{}}, {Move{6, -1}, Move{}}, {Move{2, 0}, Move{300, -200}}}) for (const char* over : {"the sky", "the ground", "the sky without a depth of its own"}) {
        const bool sky = over[4] == 's', depth = !std::strstr(over, "without");
        Target target(gpu);
        const auto still = [&](float depth) { return camera + Move{way.x * depth, way.y * depth}; };
        const auto flake = [](int x, int y, int line) { return x >= 60 && x < 63 && y >= line && y < line + 2; };
        const auto scene = [&](int line) {
            return [=](int, int x, int y) -> Given {
                if (x >= 120 && x < 150 && y >= 60) return {true, still(.1f) + Move{-9, 5}, .1f};       // a hand
                if (x >= 170 && x < 172 && y >= 20) return {true, still(.005f) + Move{3, 0}, .005f};    // a branch in the wind
                const float ground = .004f + x * 1e-5f + y * 2e-5f;
                if (flake(x, y, line)) return sky ? Given{depth, still(.02f) + Move{1, -11}, .02f} : Given{true, still(ground) + Move{1, -11}, ground};
                return sky && !Ground(y) ? Given{false, kSkyGiven} : Given{true, still(ground), ground};
            };
        };
        for (const int line : {-99, 29, 40, 51}) target.Frame(camera, scene(line), true, way);
        // Where the picture has a place that was at `line` some frames ago.
        const auto was = [&](int line, int frames) {
            const auto move = still(sky ? 0 : .004f + 60 * 1e-5f + 40 * 2e-5f);
            return std::pair{60 - static_cast<int>(std::lround(move.x * frames)), line - static_cast<int>(std::lround(move.y * frames))};
        };
        const auto tower = [](int x, int y) { return x == 2 * 90 && y > 30 && y < 180; };
        const auto copy = [&](int x, int y, int line, int frames) {
            const auto [left, top] = was(line, frames);
            return x >= 2 * left && x < 2 * left + 6 && y >= 2 * top && y < 2 * top + 4;
        };
        const auto shown = target.Clean([&](int, int x, int y) { return flake(x, y, 51) ? kDark : kBright; },
                                        [&](int, int x, int y) { return tower(x, y) || flake(x / 2, y / 2, 51) || copy(x, y, 40, 1) || copy(x, y, 29, 2) ? kDark : kBright; });
        for (int eye = 0; eye < 2; ++eye) {
            int left = 0, gone = 0, other = 0;
            for (int y = 0; y < 2 * static_cast<int>(kHeight); ++y) for (int x = 0; x < 2 * static_cast<int>(kEye); ++x) {
                const auto got = shown[y * 4 * kEye + eye * 2 * kEye + x];
                const bool stays = tower(x, y) || flake(x / 2, y / 2, 51);
                if (copy(x, y, 40, 1) || copy(x, y, 29, 2)) (got == kDark ? left : gone) += 1;
                else other += got != (stays ? kDark : kBright);
            }
            std::printf("eye %d: %d dots of the trail left, %d taken away, %d others changed\n", eye, left, gone, other);
            Check(!left && gone == 48 && !other, (std::string("a flake leaves nothing behind over ") + over).c_str());
        }
    }

    // What it is for. A plain accumulation with a tenth of new picture in each frame, which drops the history where another
    // thing was seen moving at that place. It is not DLSS: it shows what a reconstruction can know from these vectors.
    constexpr int kFrames = 16, kStep = 5;
    constexpr float kSky = .3f, kFlake = 1;
    for (const auto camera : {Move{}, Move{4, 0}}) {
        std::array<std::vector<float>, 2> shown;
        std::array<std::vector<Move>, 2> moved;
        std::array<float, 2> bright{}, trail{};
        Target target(gpu);
        std::array<std::vector<Move>, 2> lies;  // in the game's target: a flake writes its place and nobody cleans up
        for (auto& eye : lies) eye.assign(kEye * kHeight, kSkyGiven);
        target.Frame(camera, [](int, int, int) -> Given { return {false, kSkyGiven}; });
        for (int frame = 0; frame < kFrames; ++frame) {
            // `camera` is where a pixel of the sky was: the picture goes the other way.
            const auto flake = [&](int x, int y) {
                const int at = 100 - static_cast<int>(camera.x) * frame, line = 8 + kStep * frame;
                return x >= at && x < at + 3 && y >= line && y < line + 3;
            };
            // The jitter of the frame is in every vector that is written, so that no two frames write the same.
            const Move own = camera + Move{frame % 3 * .3f - .3f, frame % 2 * .4f - .2f - kStep};
            const auto eyes = target.Frame(camera, [&](int eye, int x, int y) -> Given {
                auto& there = lies[eye][y * kEye + x];
                if (flake(x, y)) there = own;
                return {false, there};
            });
            for (int eye = 0; eye < 2; ++eye) {
                std::vector<float> next(kEye * kHeight);
                std::vector<Move> moves(next.size());
                bright[eye] = trail[eye] = 0;
                for (int i = 0; i < static_cast<int>(next.size()); ++i) {
                    const int x = i % static_cast<int>(kEye), y = i / static_cast<int>(kEye);
                    const float now = flake(x, y) ? kFlake : kSky;
                    moves[i] = Pixels(eyes.got[eye][i], eye);
                    const int from_x = x + static_cast<int>(std::lround(moves[i].x)), from_y = y + static_cast<int>(std::lround(moves[i].y));
                    const int old = from_y * static_cast<int>(kEye) + from_x;
                    const bool known = frame && from_x >= 0 && from_x < static_cast<int>(kEye) && from_y >= 0 &&
                                       from_y < static_cast<int>(kHeight) && Near(moved[eye][old], moves[i], 1);
                    next[i] = known ? shown[eye][old] * .9f + now * .1f : now;
                    (flake(x, y) ? bright[eye] : trail[eye]) += std::abs(next[i] - kSky) / (kFlake - kSky) / 9;
                }
                shown[eye] = std::move(next);
                moved[eye] = std::move(moves);
            }
        }
        for (int eye = 0; eye < 2; ++eye)
            std::printf("eye %d: the flake has %.0f%% of its brightness and leaves %.0f%% of a flake behind it\n", eye, bright[eye] * 100, trail[eye] * 100);
        Check(std::min(bright[0], bright[1]) > .95f && std::max(trail[0], trail[1]) < .05f, "a falling flake is whole and leaves no trail");
    }
    return 0;
}
