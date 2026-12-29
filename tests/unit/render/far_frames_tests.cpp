// What stands far away, in the picture between two pairs: a tower one to five kilometres off with the sky beside it, rain in front of
// both, a moon and beams of light, while the head turns. All of it stands still in the world, so the picture between is the newest one.
// In his headset on 22 December the tower had white squares and there were three moons.
#include "render/frame_warp.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "region_bench.h"

namespace {

using bench::Must;
using bench::Pixel;
constexpr int kEye = 256, kHeight = 192;
constexpr float kNear = .1f, kUp = static_cast<float>(kHeight) / kEye, kRad = .01745329252f;

struct Look {
    float yaw, pitch;  // degrees: to the left, up
};
using Rows = std::array<float, 9>;
Rows Turned(Look look) {  // from the head to the world
    const float a = look.yaw * kRad, b = look.pitch * kRad, ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
    return {ca, sa * sb, sa * cb, 0, cb, -sb, -sa, ca * sb, ca * cb};
}
Rows Between(const Rows& then, const Rows& now) {  // from the newer head to the older one
    Rows out{};
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) for (int k = 0; k < 3; ++k) out[r * 3 + c] += then[k * 3 + r] * now[k * 3 + c];
    return out;
}
std::array<float, 2> Seen(const Rows& turn, float x, float y) {  // tangents to tangents
    std::array<float, 3> q{};
    for (int r = 0; r < 3; ++r) q[r] = turn[r * 3] * x + turn[r * 3 + 1] * y - turn[r * 3 + 2];
    return {q[0] / -q[2], q[1] / -q[2]};
}
float Across(float at) { return (at + .5f) / kEye * 2 - 1; }
float Upward(float at) { return kUp - (at + .5f) / kHeight * 2 * kUp; }

struct Spot {
    Pixel colour;
    float metres;                  // 0: the sky, whose depth is the clear value
    float own_x = 0, own_y = 0;    // what it moved by itself since the pair before, in pixels to the right and down
    bool lone = false;             // its vector holds nothing but that: the turn of the view is not in it
};
struct Pair {
    bench::ComPtr<ID3D12Resource> picture;
    render::PairMotion motion;
    std::vector<Pixel> pixels;
};

// `show`: what is there, for a place in the world (tangents) and on the picture.
template <class Show>
Pair Draw(bench::Gpu& gpu, Look then, Look now, const Show& show) {
    Pair pair;
    auto& picture = pair.pixels;
    picture.resize(std::size_t{kEye} * 2 * kHeight);
    std::vector<Pixel> depth(picture.size()), motion(picture.size());
    const auto world = Turned(now), back = Between(Turned(then), world);
    for (std::size_t i = 0; i < picture.size(); ++i) {
        const int eye = static_cast<int>(i / kEye % 2), x = static_cast<int>(i % kEye), y = static_cast<int>(i / kEye / 2);
        const float across = Across(static_cast<float>(x)), up = Upward(static_cast<float>(y));
        const auto there = Seen(world, across, up), was = Seen(back, across, up);
        const Spot spot = show(there[0], there[1], eye, x, y);
        picture[i] = spot.colour;
        const float near_over = spot.metres > 0 ? kNear / spot.metres : 0;
        std::memcpy(&depth[i], &near_over, 4);
        // As the game writes it: from here back to the pair before, as shares of the picture, and the right eye's counts twice as much.
        const float turn = spot.lone ? 0.f : 1.f;
        const float u = turn * (was[0] - across) / 2 - spot.own_x / kEye, v = turn * (up - was[1]) / (2 * kUp) - spot.own_y / kHeight;
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(u / (eye ? -1.f : -.5f)) |
                    static_cast<Pixel>(DirectX::PackedVector::XMConvertFloatToHalf(v / .5f)) << 16;
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    pair.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST);
    pair.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight};
    return pair;
}

// `known`: what the camera did is known too, as the game's own cameras tell it (decima::sky::Transfer).
render::WarpEyes Eyes(Look then, Look now, bool known) {
    constexpr std::array<float, 4> span{-1, 1, -kUp, kUp};
    const auto r = Between(Turned(then), Turned(now));
    render::WarpEye eye{span, span, kNear, span, span, {r[0], r[1], r[2], 0, r[3], r[4], r[5], 0, r[6], r[7], r[8], 0}};
    // A texel's centre as a ray, that ray from the older head, and its texel there. The last row is its depth, which divides the others.
    constexpr float kHalf = kEye / 2.f, kMiddle = kHeight / 2.f;  // both axes have as many texels to a tangent
    for (int c = 0; known && c < 3; ++c) {
        std::array<float, 3> q{};
        for (int i = 0; i < 3; ++i) q[i] = c == 0 ? r[i * 3] / kHalf : c == 1 ? -r[i * 3 + 1] / kHalf : -r[i * 3] + r[i * 3 + 1] * kMiddle / kHalf - r[i * 3 + 2];
        eye.camera[c] = kHalf * q[0] - kHalf * q[2], eye.camera[4 + c] = -kHalf * q[1] - kMiddle * q[2], eye.camera[8 + c] = -q[2];
    }
    return {eye, eye};
}

// Three looks in a row: the motion of the second pair and of the third, and the picture between them.
template <class Show>
std::vector<Pixel> Made(bench::Gpu& gpu, const std::array<Look, 3>& looks, const Show& show, float part, bool known, std::vector<Pixel>& newest) {
    std::string error;
    static auto* const warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error).release();
    Must(warp != nullptr, "the passes are made");
    warp->Restart();
    const auto frame = [&](int which) { return [&show, which](float a, float b, int eye, int x, int y) { return show(which, a, b, eye, x, y); }; };
    const auto first = Draw(gpu, looks[0], looks[0], frame(0)), a = Draw(gpu, looks[0], looks[1], frame(1)), b = Draw(gpu, looks[1], looks[2], frame(2));
    Must(warp->RecordMotion(gpu.list.Get(), a.motion, Eyes(looks[0], looks[1], known), first.picture.Get(), a.picture.Get(), error) &&
             warp->RecordMotion(gpu.list.Get(), b.motion, Eyes(looks[1], looks[2], known), a.picture.Get(), b.picture.Get(), error) &&
             warp->RecordPicture(gpu.list.Get(), a.picture.Get(), b.picture.Get(), part, error), "a picture between two pairs");
    gpu.Finish();
    newest = b.pixels;
    return gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
}

constexpr Pixel kSky = bench::Bytes(235, 240, 236, 255);
bool InTower(float a, float b) { return a > -.45f && a < .3f && b < .25f; }
Pixel Stone(float a, float b) {
    const auto light = static_cast<unsigned>(110 + 12 * std::sin(a * 40) + 8 * std::sin(b * 55));
    return bench::Bytes(light, light + 4, light + 6, 255);
}
unsigned Chance(int which, int x, int y) {
    unsigned n = static_cast<unsigned>(which) * 73856093u ^ static_cast<unsigned>(x) * 19349663u ^ static_cast<unsigned>(y) * 83492791u;
    n = (n ^ n >> 13) * 1274126177u;
    return (n ^ n >> 16) % 1000;
}

struct Wrong {
    int light = 0, dark = 0;  // pixels of sky on the tower, and of the tower in the sky, two pixels or more from the edge
};
Wrong Compare(const std::vector<Pixel>& made, const std::vector<Pixel>& newest) {
    Wrong out;
    for (int y = 4; y < kHeight - 4; ++y) for (int x = 0; x < kEye * 2; ++x) {
        const int at = x % kEye;
        if (at < 24 || at >= kEye - 24) continue;
        const auto green = [&](const std::vector<Pixel>& p, int dx, int dy) { return static_cast<int>(bench::Channel(p[static_cast<std::size_t>((y + dy) * kEye * 2 + x + dx)], 1)); };
        const bool stone = green(newest, 0, 0) < 190;
        bool inside = true;
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) inside &= (green(newest, dx, dy) < 190) == stone;
        if (!inside) continue;
        if (stone) out.light += green(made, 0, 0) > 170;
        else out.dark += green(made, 0, 0) < 205;
    }
    return out;
}

// Pixels of a second moon, however faint, two pixels or more from the one that the newest picture shows, and those of its own that are missing.
Wrong Moons(const std::vector<Pixel>& made, const std::vector<Pixel>& newest) {
    Wrong out;
    const auto light = [](const std::vector<Pixel>& from, int x, int y) { return static_cast<int>(bench::Channel(from[static_cast<std::size_t>(y * kEye * 2 + x)], 2)); };
    for (int y = 3; y < kHeight - 3; ++y) for (int x = 3; x < kEye * 2 - 3; ++x) {
        int beside = 0;
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) beside += light(newest, x + dx, y + dy) > 150;
        out.light += !beside && light(made, x, y) > 70;  // (the sky has 40, and a copy that only one of the two pictures shows has half of the moon's light)
        out.dark += light(newest, x, y) > 150 && light(made, x, y) < 150 && (beside == 25 || light(made, x, y) < 90);
    }
    return out;
}

float Contrast(const std::vector<Pixel>& picture) {  // how far the pixels stand from their mean, away from the borders
    float sum = 0, squares = 0;
    int count = 0;
    for (int y = 40; y < kHeight - 40; ++y) for (int x = 50; x < kEye - 50; ++x) {
        const auto light = static_cast<float>(bench::Channel(picture[static_cast<std::size_t>(y * kEye * 2 + x)], 1));
        sum += light, squares += light * light, ++count;
    }
    return std::sqrt(squares / count - sum / count * (sum / count));
}

}  // namespace

int main() {
    bench::Gpu gpu;
    const std::array<Look, 3> turning{{{3, -2}, {0, 0}, {-3, 2}}};
    std::vector<Pixel> newest;
    bool clean = true, behind = true, one = true, fine = true, falls = true;
    for (const float metres : {900.f, 1500.f, 5000.f}) for (const float part : {1 / 3.f, 2 / 3.f}) for (const bool known : {true, false}) {
        // One texel in twenty holds a drop. Those before the sky have vectors without the turn of the view, as his must have had.
        const auto rain = [&](int which, float a, float b, int, int x, int y) {
            const bool tower = InTower(a, b);
            Spot spot = tower ? Spot{Stone(a, b), metres} : Spot{kSky, 0};
            if (Chance(which, x, y / 3) < 50) spot.own_y = 14, spot.own_x = 2, spot.lone = !tower;
            return spot;
        };
        const auto wrong = Compare(Made(gpu, turning, rain, part, known, newest), newest);
        std::printf("%.0f m, part %.2f, %s: %d pixels of sky on the tower, %d of the tower in the sky\n", metres, part, known ? "cameras known" : "unknown", wrong.light, wrong.dark);
        if (known) clean &= !wrong.light && !wrong.dark;
        else behind &= wrong.light <= 20;
    }
    // In his recording of 22 December each made picture shows the moon where it is and a paler one beside it, one or two thirds of the way
    // that the stick turned him between two pairs. So its vector says that it stays where it is on the picture. It must have a depth too:
    // sky_motion.hlsl would have given it the camera's move otherwise. (radius: in pixels of the vectors, his has about 14)
    // In the simulator at dusk pieces of a moon a third of the view wide flew off, with the head at rest too: there the vectors differ from
    // pixel to pixel, so none of them has neighbours like it, as a drop has none.
    enum class Moon { NoDepth, WrongWay, Far, BehindRidge, Noise, Slope };
    for (const float radius : {60.f, 14.f, 5.f, 2.f}) for (const float turn : {0.f, 2.4f, 19.f}) for (const Moon kind : {Moon::NoDepth, Moon::WrongWay, Moon::Far, Moon::BehindRidge, Moon::Noise, Moon::Slope}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        const bool deep = kind == Moon::Far || kind == Moon::BehindRidge, torn = kind == Moon::Noise || kind == Moon::Slope;
        if (deep ? turn == 0 || radius == 60 : radius < 5 || (torn ? radius < 14 : radius == 60)) continue;  // (as small as a flake without a depth: those go their own way)
        const auto moon = [&](int which, float a, float b, int, int x, int y) {
            if (kind == Moon::BehindRidge && b < .2f + .3f * std::abs(a - .1f)) return Spot{bench::Bytes(8, 10, 14, 255), 1500};
            if (std::hypot(a - .1f, b - .2f) >= radius / (kEye / 2.f)) return Spot{bench::Bytes(20, 24, 40, 255), 0};
            const float right = kind == Moon::WrongWay ? 20.f : kind == Moon::Noise ? static_cast<float>(Chance(which, x, y)) / 25 - 20 : kind == Moon::Slope ? (a - .1f) * 70 : 0.f;
            const float down = kind == Moon::WrongWay ? 12.f : kind == Moon::Noise ? static_cast<float>(Chance(which + 7, x, y)) / 25 - 20 : kind == Moon::Slope ? (b - .2f) * 60 : 0.f;
            return Spot{bench::Bytes(240, 236, 220, 255), deep ? 20000.f : 0.f, right, down, true};
        };
        const auto wrong = Moons(Made(gpu, {{{turn, -turn / 2}, {0, 0}, {-turn, turn / 2}}}, moon, part, true, newest), newest);
        std::printf("a moon of %.0f, kind %d, %.1f degrees, part %.2f: %d pixels of another one, %d of its own missing\n", radius, static_cast<int>(kind), turn, part, wrong.light, wrong.dark);
        one &= !wrong.light && wrong.dark <= 2;  // (a pixel in each eye, where it meets the ridge)
    }
    for (const float part : {1 / 3.f, 2 / 3.f}) {
        // Flakes of three pixels before a dark sky, twelve to the right and six down with each pair: between two pairs they are between.
        const auto flake = [](int x, int y, int steps) { return x > 40 && x < 216 && y > 30 && y < 162 && (x - 12 * steps + 48) % 48 / 3 == 5 && (y - 6 * steps + 40) % 40 / 3 == 5; };
        const auto snow = [&](int which, float, float, int, int x, int y) {
            return flake(x, y, which) ? Spot{bench::Bytes(230, 230, 230, 255), 0, 12, 6} : Spot{bench::Bytes(30, 34, 44, 255), 0};
        };
        const auto made = Made(gpu, {}, snow, part, true, newest);
        int there = 0, all = 0, stray = 0;
        const int right = static_cast<int>(std::lround(12 * (1 - part))), down = static_cast<int>(std::lround(6 * (1 - part)));
        for (int y = 45; y < 145; ++y) for (int x = 60; x < 196; ++x) {
            const bool bright = bench::Channel(made[static_cast<std::size_t>(y * kEye * 2 + x)], 1) > 120, wanted = flake(x + right, y + down, 2);
            all += wanted, there += wanted && bright, stray += bright && !wanted;
        }
        std::printf("part %.2f: %d of %d pixels of flakes on their way, %d elsewhere\n", part, there, all, stray);
        falls &= there > all * 9 / 10 && stray < all / 10;
    }
    int torn = 0;
    for (const float light : {150.f, -110.f}) for (const float turn : {1.f, 3.f, 8.f}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        std::array<int, 2> off{};  // with vectors that are wrong, and with none of their own
        for (const bool wrong : {true, false}) {
            // Beams of light that stand on the horizon, two or three pixels wide. In the simulator's recordings at dusk their vectors lead up to
            // 200 pixels aside, each length of a beam its own way, and what is around them moves as the camera did: as thin as drops.
            const auto beams = [&](int which, float a, float b, int, int, int y) {
                const float at = a * kEye / 2 + 400, from = at - 36 * std::floor(at / 36) - 18, bright = std::exp(-from * from / 1.6f);
                if (b < -.3f) return Spot{Stone(a, b), 1500};
                const auto shade = static_cast<unsigned>((light > 0 ? 40 : 200) + light * bright);
                const auto length = static_cast<float>(Chance(which, static_cast<int>(at / 36), y / 9));
                Spot spot{bench::Bytes(shade, shade, shade, 255), 0};
                if (wrong && bright > .1f) spot.own_x = length / 8 - 62, spot.own_y = length / 25 - 20, spot.lone = true;
                return spot;
            };
            const auto made = Made(gpu, {{{turn, 0}, {0, 0}, {-turn, 0}}}, beams, part, true, newest);
            for (int y = 4; y < kHeight - 4; ++y) for (int x = 0; x < kEye * 2; ++x) {
                const auto i = static_cast<std::size_t>(y * kEye * 2 + x);
                if (x % kEye >= 44 && x % kEye < kEye - 44) off[wrong ? 0 : 1] += std::abs(static_cast<int>(bench::Channel(made[i], 1)) - static_cast<int>(bench::Channel(newest[i], 1))) > 40;
            }
        }
        std::printf("%s beams before the sky, %.0f degrees, part %.2f: %d pixels off, %d when their vectors are right\n", light > 0 ? "bright" : "dark", turn, part, off[0], off[1]);
        torn = std::max(torn, off[0] - off[1]);
    }
    int broken = 0;
    for (const float part : {1 / 3.f, 2 / 3.f}) {
        // The game leaves whatever it had in the vectors of the sky. In a calm pair that can lie within a texel of what the camera did:
        // half a texel aside, the sky ate into the masts beside a far tower. All stands still here, so the picture is the newest.
        const auto masts = [](int, float, float, int, int x, int) {
            const int at = x % 16;  // (less than two pixels wide: half of its colour is on a pixel with the depth of the sky)
            if (at == 0) return Spot{bench::Bytes(60, 66, 68, 255), 420};
            return Spot{at == 1 ? bench::Bytes(148, 153, 152, 255) : kSky, 0, .7f, -.8f, true};
        };
        const auto made = Made(gpu, {}, masts, part, true, newest);
        int off = 0;
        for (std::size_t i = 0; i < made.size(); ++i) off += std::abs(static_cast<int>(bench::Channel(made[i], 1)) - static_cast<int>(bench::Channel(newest[i], 1))) > 12;
        std::printf("masts before a sky with a leftover vector, part %.2f: %d of %zu pixels off\n", part, off, made.size());
        broken = std::max(broken, off);
    }
    int cracks = 0;
    for (const int lit : {1, 2}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        // A shot at night: one of the two pictures has a wide light over everything that is far. A post goes on before it, and what the post
        // hides in one of them needs its share of the light too. (SEEN in the simulator, S100/trials/002-scenesrec, 302.)
        constexpr int kStep = 5, kWide = 20;
        const auto shot = [&](int which, float a, float b, int, int x, int) {
            const int at = x - 100 - kStep * which;
            if (at >= 0 && at < kWide) return Spot{bench::Bytes(20, 22, 24, 255), 1, kStep, 0};
            const auto shade = static_cast<unsigned>(70 + (which == lit ? 130 : 0) + 6 * std::sin(a * 9) + 5 * std::sin(b * 11));
            return Spot{bench::Bytes(shade, shade, shade, 255), 1500};
        };
        const auto made = Made(gpu, {}, shot, part, true, newest);
        const float post = 100 + kStep * (1 + part), light = 70 + 130 * (lit == 1 ? 1 - part : part);
        int off = 0;
        for (int y = 10; y < kHeight - 10; ++y) for (int x = 40; x < kEye - 40; ++x) {
            const float from = static_cast<float>(x) - post;
            if (from > -2 && from < kWide + 1) continue;  // (its edge is mixed)
            off += std::abs(static_cast<float>(bench::Channel(made[static_cast<std::size_t>(y * kEye * 2 + x)], 1)) - light) > 25;
        }
        std::printf("a shot in picture %d, part %.2f: %d pixels off beside the post\n", lit, part, off);
        cracks = std::max(cracks, off);
    }
    int flung = 0, lost = 0;
    for (const float turn : {0.f, 3.f}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        // Now and then the game gives each texel of a bush a vector to anywhere, up to 230 texels aside, for one pair. In his recording of 23 December
        // (18:01, video 27:45.07) that threw black bits of grass over the rocks and up into the sky. (MEASURED in the simulator's recordings:
        // S100, 105 and others.) What does walk there, in one dark colour, goes on walking.
        std::array<int, 2> off{};  // with vectors to anywhere, and with none of their own
        int missing = 0;
        for (const bool wild : {true, false}) {
            const auto field = [&](int which, float a, float b, int, int x, int y) {
                const int at = x - 90 - 9 * which;
                if (at >= 0 && at < 14 && y >= 90 && y < 120) return Spot{bench::Bytes(24, 22, 20, 255), 18, 9, 0};
                const float column = a * kEye / 2 + 400, clump = std::floor(column / 24), up = b * kEye / 2 + 14 + 6 * std::sin(clump * 5);
                const bool blade = std::sin(column * 1.9f + clump) * 9 > up && up > -22 && column - clump * 24 > 5;
                if (!blade) return b > -.12f ? Spot{kSky, 0} : Spot{Stone(a * 2, b * 3), 22};
                const auto shade = static_cast<unsigned>(38 + 14 * std::sin(column * 2.3f + b * 60));
                Spot spot{bench::Bytes(shade, shade + 14, shade, 255), 20};
                if (wild && which == 2) spot.own_x = static_cast<float>(Chance(5, x, y)) / 9 - 55, spot.own_y = static_cast<float>(Chance(9, x, y)) / 14 - 10;
                return spot;
            };
            const auto made = Made(gpu, {{{turn, 0}, {0, 0}, {-turn, 0}}}, field, part, true, newest);
            const float walker = 90 + 9 * (1 + part);
            for (int y = 4; y < kHeight - 4; ++y) for (int x = 24; x < kEye - 24; ++x) {
                const auto i = static_cast<std::size_t>(y * kEye * 2 + x);
                const float at = static_cast<float>(x) - walker;
                const int is = static_cast<int>(bench::Channel(made[i], 1));
                if (y >= 88 && y < 122 && at > -12 && at < 26) missing += wild && y >= 92 && y < 118 && at >= 1 && at <= 12 && is > 60;
                else off[wild ? 0 : 1] += std::abs(is - static_cast<int>(bench::Channel(newest[i], 1))) > 40;
            }
        }
        std::printf("grass with vectors to anywhere, %.0f degrees, part %.2f: %d pixels off, %d when they are right, %d of the walker missing\n", turn, part, off[0], off[1], missing);
        flung = std::max(flung, off[0] - off[1]), lost = std::max(lost, missing);
    }
    int usual = 0, most = 0;  // pixels off after turns that DLSS joins too, and after quicker ones
    for (const float turn : {10.f, 19.f, 35.f, 47.f}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        // The cameras of two pairs stand this far apart in a quick look (own_motion_tests.cpp). All stands still, near and far.
        const auto still = [](int, float a, float b, int, int, int) {
            if (InTower(a, b)) return Spot{Stone(a, b), 1500};
            return b < -.4f ? Spot{Stone(a + 3, b * 2), 3 / -b} : Spot{kSky, 0};
        };
        const auto made = Made(gpu, {{{2 * turn, 0}, {turn, 0}, {0, 0}}}, still, part, true, newest);
        int off = 0;
        for (std::size_t i = 0; i < made.size(); ++i) off += std::abs(static_cast<int>(bench::Channel(made[i], 1)) - static_cast<int>(bench::Channel(newest[i], 1))) > 30;
        std::printf("%.0f degrees from pair to pair, part %.2f: %d of %zu pixels off\n", turn, part, off, made.size());
        auto& worst = turn < 20 ? usual : most;
        worst = std::max(worst, off);
    }
    for (const float strong : {60.f, 3.f}) for (const float part : {1 / 3.f, 2 / 3.f}) {
        // Lines three and a half pixels apart: the picture that is moved by parts of a pixel must not wash them out, nor what is as faint as cloth or sand.
        const auto lines = [&](int, float a, float b, int, int, int) {
            const auto light = static_cast<unsigned>(128.5f + strong * std::sin(a * kEye / 2 * 1.795f) * std::cos(b * kEye / 2 * .4f));
            return Spot{bench::Bytes(light, light, light, 255), 20};
        };
        const auto made = Made(gpu, turning, lines, part, true, newest);
        const float kept = Contrast(made) / Contrast(newest);
        std::printf("part %.2f: %.1f%% of the contrast of fine lines, %.0f of 255 strong\n", part, kept * 100, strong);
        fine &= kept > .93f && kept < 1.05f;
    }
    bench::Check(clean, "rain takes nothing of a far tower away and puts no sky on it");
    bench::Check(behind, "without the cameras the sky still stays behind the tower");
    bench::Check(one, "there is one moon while the head turns");
    bench::Check(falls, "flakes before the sky go on falling between two pairs");
    bench::Check(torn < 20, "a beam of light before the sky stays in one piece");
    bench::Check(cracks < 20, "a light that is in one picture only has no cracks");
    bench::Check(flung < 60, "grass whose vectors lead anywhere stays where it is");
    bench::Check(lost < 10, "what walks before it goes on walking");
    bench::Check(!broken, "what the game left in the vectors of the sky does not break a thin mast");
    bench::Check(most * 2 <= usual * 3, "a quick look leaves about as few pixels off as a slow one");
    bench::Check(fine, "a made picture is as sharp as the real ones");
    return 0;
}
