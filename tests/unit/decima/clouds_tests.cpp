// Where the second eye's own clouds lie in the cloud picture that the first eye's wide record traced.
#include "decima/clouds.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "clouds: %s\n", why);
    std::exit(1);
}

bool Near(float a, float b) { return std::abs(a - b) < 1e-4f; }

template <class T>
void Put(void* base, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(base) + offset, &value, sizeof value);
}

void Bands() {
    using namespace decima::clouds;
    // The simulator's lenses again: the right eye sees 44 degrees inward and 54 outward, and the wide record reaches 2L + R.
    const float in = std::tan(44 * 3.14159265f / 180), out = std::tan(54 * 3.14159265f / 180);
    const Reach wide{-(2 * in + out), out}, left_eye{-out, in};
    const Extent whole{0, 3440}, half{0, 1720};
    Check(BandOf(wide, left_eye, whole, half, 1720, 3440) == Band{709, 860}, "a pair that fills the target: 0.41 of the picture, half of it wide");
    Check(BandOf({-3, 1}, {-1, 1}, whole, half, 1720, 3440) == Band{860, 860}, "equal lenses: the right half, which is the first eye's own");
    // The simulator draws each eye 1032 pixels wide, in the top left corner of a 3440 pixel target: the wide record covers 2064 of
    // them, which are 1032 of the picture's 1720.
    const Extent record{0, 2064}, tile{0, 1032};
    Check(BandOf(wide, left_eye, record, tile, 1720, 3440) == Band{426, 516}, "the wide record fills only the left of the picture, and so does the band");
    Check(BandOf({-3, 1}, {-1, 1}, record, tile, 1720, 3440) == Band{516, 516}, "equal lenses there: the eye's own half of the record");
    Check(BandOf(wide, left_eye, {200, 2264}, tile, 1720, 3440) == Band{526, 516}, "a record that starts later moves the band with it");
    // At reduced render scale most of the texture after the first viewport is old data.
    const Extent ofxr{0, 2144}, one{0, 1072};
    Check(!BandOf({-3, 1}, {-0.8f, 1.2f}, ofxr, one, 1792, 3584),
          "54 columns beyond the drawn region are stale even though the texture has room");
    Check(BandOf({-3, 1}, {-0.997f, 1.003f}, ofxr, one, 1792, 3584) == Band{536, 536} &&
              BandOf({-3, 1}, {-0.992f, 1.008f}, ofxr, one, 1792, 3584) == Band{536, 536},
          "one or two columns of rounding are moved back into the drawn region without narrowing the band");
    Check(!BandOf({-3, 1}, {-0.989f, 1.011f}, ofxr, one, 1792, 3584),
          "three columns outside the viewport are too many");
    Check(BandOf({-3, 1}, {-3.005f, 1}, {200, 2264}, tile, 1720, 3440) == Band{100, 516} &&
              !BandOf({-3, 1}, {-3.02f, 1}, {200, 2264}, tile, 1720, 3440),
          "the same tolerance protects the beginning of an offset viewport");
    // The logged reaches are rounded to three decimals, unlike the column counts.
    const Reach headset{-0.153f, 0.069f}, own{-0.069f, 0.042f};
    const auto full = BandOf(headset, own, {0, 2448}, {0, 1224}, 2048, 4096);
    Check(BandOf(headset, own, ofxr, one, 1792, 3584) == Band{406, 536} &&
              full && full->width == 612 && std::abs(full->from - 464) <= 2,
          "both recorded headset bands keep their full width");
    Check(BandOf(wide, left_eye, {0, 1720}, {0, 860}, 860, 1720) == Band{355, 430}, "another picture size takes the same share");
    Check(!BandOf(wide, left_eye, whole, half, 491, 3440), "a picture that cannot hold the band twice has no room for the exchange");
    Check(BandOf({-3, 1}, {-0.995f, 1}, whole, half, 1720, 3440) == Band{860, 860}, "a band two pixels past the edge is moved in");
    Check(!BandOf({-3, 1}, {-0.99f, 1}, whole, half, 1720, 3440), "four pixels past the edge is too far");
    Check(!BandOf({-1, 1}, {-1, 1}, whole, half, 1720, 3440) && !BandOf({-3, 0}, {-1, 1}, whole, half, 1720, 3440),
          "a first eye that is not a wide record is refused");
    Check(!BandOf(wide, {1, 1}, whole, half, 1720, 3440) && !BandOf(wide, {-1, -1}, whole, half, 1720, 3440), "so is a second eye with no two sides");
    Check(!BandOf(wide, left_eye, whole, half, 0, 3440) && !BandOf(wide, left_eye, whole, {0, 0}, 1720, 3440) &&
              !BandOf(wide, left_eye, whole, {0, 3441}, 1720, 3440) && !BandOf(wide, left_eye, whole, {10, 1000}, 1720, 3440),
          "and a tile that is not the left of the target");
    Check(!BandOf(wide, left_eye, {0, 3441}, half, 1720, 3440) && !BandOf(wide, left_eye, {5, 5}, half, 1720, 3440) &&
              !BandOf(wide, left_eye, {-1, 100}, half, 1720, 3440),
          "nor a record that is not in it");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Check(!BandOf({nan, 1}, left_eye, whole, half, 1720, 3440) && !BandOf(wide, {-1, nan}, whole, half, 1720, 3440), "numbers that are not numbers");
    const Extent old{0, 2064, 0, 1160}, current{0, 920, 0, 1040};
    Check(!BandOf(wide, left_eye, old, current, 1720, 3440), "an old raster is not the current pair even with room in the target");
    Check(!BandOf(wide, left_eye, {0, 1840, 0, 960}, current, 1720, 3440), "a partial trace cannot supply missing rows");
    Check(!BandOf(wide, left_eye, {0, 1840, 20, 1040}, current, 1720, 3440), "the top scanline must also agree");
    Check(!BandOf(wide, {-out, std::numeric_limits<float>::infinity()}, record, tile, 1720, 3440),
          "an infinite far edge is not a lens");
    Check(BandOf(wide, left_eye, {0, 1848, 0, 1040}, current, 1720, 3440).has_value(),
          "the second tile still follows the native eight-column split");
}

void Pictures() {
    using namespace decima::clouds;
    const PictureShape seen{1720, 720, 1, 1, 3, 10};
    Check(IsCloudPicture(seen), "the cloud picture of the game");
    auto other = seen;
    other.width = 4;
    other.height = 4;
    other.format = 91;
    Check(!IsCloudPicture(other), "the 4 x 4 picture that stands in without clouds is not one");
    other = seen;
    other.width = 4;
    Check(!IsCloudPicture(other), "nor one that is only four wide");
    for (const auto& changed : {PictureShape{1720, 720, 2, 1, 3, 10}, PictureShape{1720, 720, 1, 2, 3, 10}, PictureShape{1720, 720, 1, 1, 4, 10}})
        Check(!IsCloudPicture(changed), "mips, layers and a volume are not what was seen");
    auto other_format = seen;
    other_format.format = 28;
    Check(IsCloudPicture(other_format), "a picture of the cloud's size in another format is still moved, byte for byte");
    for (const int incompatible : {0, 45, 71, 103}) {
        other_format.format = incompatible;
        Check(!IsCloudPicture(other_format), "an unknown, depth, compressed or planar format cannot be moved by ordinary pixel columns");
    }
}

void Reads() {
    using namespace decima::clouds;
    std::vector<std::byte> view(0x300), texture(0x40);
    Put(view.data(), kReachLeft, -3.31f);
    Put(view.data(), kReachRight, 1.38f);
    Put(view.data(), kViewport, std::array<std::int32_t, 4>{0, 0, 1720, 1440});
    Put(texture.data(), 0x2C, std::uint32_t{3440 | (1440 << 15)});
    const auto reach = ReadReach(view.data());
    Check(reach && reach->left == -3.31f && reach->right == 1.38f, "how far a view reaches");
    const auto drawn = ReadViewport(view.data());
    Check(drawn && drawn->from == 0 && drawn->to == 1720 && ReadWidth(texture.data()) == 3440, "the viewport and the target");
    Check(drawn->top == 0 && drawn->bottom == 1440, "the height comes from the same viewport as the width");
    Put(texture.data(), 0x2C, std::uint32_t{3072 | (1728 << 15)});
    const Extent first{0, 1840, 0, 1040}, second{0, 920, 0, 1040};
    Check(BandRows(texture.data(), first, second, 1536, 864) == 522, "all traced rows plus two rows of filter margin at 60 percent");
    Check(BandRows(texture.data(), {0, 1840, 0, 1041}, {0, 920, 0, 1041}, 1536, 864) == 523, "a half texel rounds up");
    Check(BandRows(texture.data(), first, {0, 920, 1, 1040}, 1536, 864) == 864 &&
              BandRows(texture.data(), first, second, 1720, 864) == 864 &&
              BandRows(texture.data(), first, {0, 920, 0, 1000}, 1536, 864) == 864 &&
              BandRows(texture.data(), first, {0, 880, 0, 1040}, 1536, 864) == 864 &&
              BandRows(texture.data(), first, second, 1536, 720) == 720 &&
              BandRows(nullptr, first, second, 1536, 864) == 864 &&
              BandRows(texture.data(), {0, 3072, 0, 1728}, {0, 1536, 0, 1728}, 1536, 864) == 864,
          "different, full size or unknown traces retain every row");
    Put(view.data(), kViewport, std::array<std::int32_t, 4>{0, 20, 1720, 20});
    Check(!ReadViewport(view.data()), "an empty vertical interval contains no cloud trace");
    Put(view.data(), kViewport, std::array<std::int32_t, 4>{100, 0, 100, 1440});
    Check(!ReadViewport(view.data()) && !ReadReach(nullptr) && !ReadViewport(nullptr) && !ReadWidth(nullptr), "nothing from nothing");
    Put(texture.data(), 0x2C, std::uint32_t{0});
    Check(!ReadWidth(texture.data()), "a texture with no width");
}

// A context that holds the address of what a list would be: an object whose table starts with a method.
void CommandLists() {
    using namespace decima::clouds;
    const HMODULE direct3d = LoadLibraryW(L"d3d12.dll");
    Check(direct3d != nullptr, "Direct3D 12 is here");
    const auto method = reinterpret_cast<std::uintptr_t>(GetProcAddress(direct3d, "D3D12CreateDevice"));
    const auto elsewhere = reinterpret_cast<std::uintptr_t>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTickCount"));
    std::array<std::uintptr_t, 4> table{method, 0, 0, 0}, wrong{elsewhere, 0, 0, 0};
    std::array<const void*, 1> list{table.data()}, imposter{wrong.data()};
    std::vector<std::byte> context(0xE00);
    Put(context.data(), kContextCommandList, static_cast<const void*>(list.data()));
    Check(CommandListOf(context.data()) == list.data(), "an object whose first method is in Direct3D 12 is a list");
    Put(context.data(), kContextCommandList, static_cast<const void*>(imposter.data()));
    Check(!CommandListOf(context.data()), "one whose first method is in another module is not");
    Put(context.data(), kContextCommandList, static_cast<const void*>(nullptr));
    Check(!CommandListOf(context.data()) && !CommandListOf(nullptr), "no list is no list");
    Put(context.data(), kContextCommandList, std::uintptr_t{0x10});
    Check(!CommandListOf(context.data()), "an address that cannot be read");
    Check(IsDirect3DObject(list.data()) && !IsDirect3DObject(imposter.data()) && !IsDirect3DObject(nullptr) &&
              !IsDirect3DObject(reinterpret_cast<const void*>(std::uintptr_t{0x10})),
          "any object, a picture as much as a list, is asked nothing unless its first method is in Direct3D 12");
}

void HighClouds() {
    using namespace decima::clouds;
    std::array<std::byte, 0xE0> world{};
    std::array<std::byte, 0x418> slots{};
    std::array<std::byte, 0x20> entry{}, texture{};
    Put(world.data(), 0xD0, slots.data());
    Put(slots.data(), 0x408, entry.data());
    Put(entry.data(), 0x10, texture.data());
    Check(CirrusOf(world.data()) == texture.data(), "the high clouds have their own texture after both alternating pairs");
    Put(slots.data(), 0x408, std::uintptr_t{0x10});
    Check(!CirrusOf(world.data()) && !CirrusOf(nullptr), "a missing render target is left alone");

    std::array<std::byte, 0xDC0> context{};
    std::array<std::byte, 3 * 0x48> map{};
    Put(context.data(), 0xDB0, map.data());
    Put(context.data(), 0xDBC, 3u);
    auto* row = map.data() + 2 * 0x48;
    Put(row, 0, texture.data());
    Put(row, 0x18, 1u);
    Put(row, 0x1C, 0xFFFF00C0u);
    Check(!ReadsOnly(context.data(), texture.data()), "an unused bucket is no evidence");
    Put(row, 0x40, std::uint8_t{1});
    Check(ReadsOnly(context.data(), texture.data()), "first used as a shader resource and left in that state");
    Check(!ReadsOnly(context.data(), entry.data()) && !ReadsOnly(nullptr, texture.data()), "the record must match the resource");
    Put(row, 0x1C, 0x00C00008u);
    Check(!ReadsOnly(context.data(), texture.data()), "a texture written first cannot be borrowed");
    Put(row, 0x1C, 0xFFFF00C0u);
    Put(row, 0x18, 2u);
    Check(!ReadsOnly(context.data(), texture.data()), "one state is not enough for two subresources");
    Put(context.data(), 0xDBC, 0xFFFFFFFFu);
    Check(!ReadsOnly(context.data(), texture.data()), "do not walk a corrupt resource table");
}

// The hand before the first eye no longer ends the rays that the second eye needs.
void WholeSky() {
    using namespace decima::clouds;
    std::array<std::byte, 0x40> state{};
    std::array<std::byte, 0x4E0> block{};
    int nearest = 0, farthest = 0;
    block.fill(std::byte{0x5A});
    Put(state.data(), kStateNearest, &nearest);
    Put(state.data(), kStateFarthest, &farthest);
    Put(block.data(), kBlockNearest, &nearest);
    Put(block.data(), kBlockFarthest, &farthest);
    Put(block.data(), kBlockFarPlane, 9968.f);
    const auto before = block;
    Check(TraceWholeSky(state.data(), block.data()), "the block of the game is taken");
    float plane = 0;
    std::memcpy(&plane, block.data() + kBlockFarPlane, sizeof plane);
    Check(plane > 0 && plane < 0.1f, "a hand at 0.1 m, the nearest that was seen in the trace, is already beyond the far plane");
    auto rest = block;
    Put(rest.data(), kBlockFarPlane, 9968.f);
    Check(rest == before, "nothing else of the block changes");
    const auto refused = [&](const char* why) {
        const auto given = block;
        Check(!TraceWholeSky(state.data(), block.data()) && block == given, why);
        block = before;
    };
    refused("a far plane that is already near is not the game's");
    Put(block.data(), kBlockFarthest, &nearest);
    refused("a block without the state's own two depths is not the one that was read");
    for (const float odd : {0.f, -9968.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        Put(block.data(), kBlockFarPlane, odd);
        refused("a number that is no distance is left alone");
    }
    Check(!TraceWholeSky(nullptr, block.data()) && !TraceWholeSky(state.data(), nullptr) && block == before, "nothing from nothing");
    state.fill(std::byte{});
    Put(block.data(), kBlockNearest, std::uintptr_t{0});
    Put(block.data(), kBlockFarthest, std::uintptr_t{0});
    Check(!TraceWholeSky(state.data(), block.data()), "two empty places are not two pictures");
}

// The pass before the trace knows only how wide a view opens. Through a pair's wide lens it looked 0.84 beside the trace.
void OwnLens() {
    using namespace decima::clouds;
    std::vector<std::byte> view(0x300);
    const auto camera = [&](std::array<float, 6> sides, std::int32_t kind) {  // near, far, top, bottom, left, right
        Put(view.data(), 0x60, sides);
        Put(view.data(), 0x78, kind);
        return LensOf(view.data());
    };
    const auto wide = camera({.05f, 50000, .06f, -.065f, -.153f, .069f}, 0);
    Check(wide && Near(wide->left, -3.06f) && Near(wide->right, 1.38f) && Near(wide->bottom, -1.3f) && Near(wide->top, 1.2f),
          "the lens of the wide record as the headset's log gives it");
    // What the game works out at 0x2586272 to 0x25862F0: half the angle from top to bottom, and the width by the view's shape.
    const auto even = [](const Lens& own) {
        const float up = std::tan((std::atan(own.top) + std::atan(-own.bottom)) * 57.2958f * .5f * .0174533f);
        const float side = (own.right - own.left) / (own.top - own.bottom) * up;
        return Lens{-side, side, -up, up};
    };
    const auto given = even(*wide);
    Check(IsEvenLens(given, *wide, 1, 32000), "the lens that the first pass asks for is known by its numbers");
    Check(std::abs((wide->left + wide->right) / 2 + .84f) < 1e-3f && std::abs(given.right + given.left) < 1e-6f,
          "and its middle lies 0.84 beside the middle of the trace");
    Check(!IsEvenLens(given, *wide, .05f, 32000) && !IsEvenLens(given, *wide, 1, 50000), "other planes are another matrix");
    Check(!IsEvenLens(*wide, *wide, 1, 32000), "a lens that is not even is not the first pass's");
    Check(!IsEvenLens({-1, 1, -1, 1}, *wide, 1, 32000), "nor is an even one that opens otherwise");
    const auto level = camera({.1f, 1000, .05f, -.05f, -.1f, .1f}, 0);
    Check(level && IsEvenLens(even(*level), *level, 1, 32000) && Near(even(*level).right, level->right) && Near(even(*level).top, level->top),
          "the game's own camera gets the lens it had");
    Check(!camera({.05f, 50000, .06f, -.065f, -.153f, .069f}, 1), "a view without perspective has no such lens");
    Check(!camera({0, 50000, .06f, -.065f, -.153f, .069f}, 0) && !camera({.05f, 50000, .06f, -.065f, .01f, .069f}, 0) &&
              !camera({.05f, 50000, std::numeric_limits<float>::quiet_NaN(), -.065f, -.153f, .069f}, 0) && !LensOf(nullptr),
          "nor has one that cannot be read or does not look ahead");
}

}  // namespace

int main() {
    using decima::clouds::SecondEye;
    // The simulator's lenses: 44 degrees inward and 54 outward, mirrored between the eyes.
    const float in = std::tan(44 * 3.14159265f / 180), out = std::tan(54 * 3.14159265f / 180);
    const auto mirrored = SecondEye(in, out, out, in);
    Check(Near(mirrored.from, in / (in + out)) && Near(mirrored.to, in / (in + out) + 0.5f),
          "mirrored lenses: from L/(L+R) of the picture, half of it wide");
    Check(Near(mirrored.from, 0.41232f), "which is 0.41 with the simulator's lenses, not the left half the eye reads");
    const auto equal = SecondEye(1, 1, 1, 1);
    Check(Near(equal.from, 0.5f) && Near(equal.to, 1), "equal lenses (the same trial): the first eye's own half");
    const auto wide = SecondEye(1, 1, 1.5f, 0.5f);
    Check(Near(wide.from, 0.375f) && Near(wide.to, 0.875f), "an eye that sees more to its left starts further left");
    Bands();
    Pictures();
    Reads();
    CommandLists();
    HighClouds();
    WholeSky();
    OwnLens();
    std::puts("clouds: all passed");
}
