// SPDX-License-Identifier: GPL-3.0-only
// The grains of the extra picture are born where the first eye drew it, whatever lens the game's own view has.
#include "decima/extra_grains.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using namespace decima;
using Rect = std::array<std::int32_t, 4>;
bool g_builders_work = true;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "extra grains: %s\n", why);
    std::exit(1);
}

template <class T>
void Put(void* base, std::size_t offset, const T& data) { std::memcpy(static_cast<std::byte*>(base) + offset, &data, sizeof data); }
template <class T>
T Get(const void* base, std::size_t offset) {
    T result{};
    std::memcpy(&result, static_cast<const std::byte*>(base) + offset, sizeof result);
    return result;
}

bool SetCamera(void* camera, const void* frustum) {
    if (!g_builders_work) return false;
    std::memcpy(camera, frustum, 0x60);
    std::array<float, 24> planes{};
    for (std::size_t i = 0; i < planes.size(); i += 4) planes[i] = 1;
    Put(camera, 0x60, planes);
    Put(camera, 0xC0, 6);
    std::array<float, 16> projection{};
    projection[0] = projection[5] = projection[10] = projection[15] = 1;
    Put(camera, 0x110, projection);
    Put(camera, 0x1A0, projection);
    return true;
}

void MakeRecord(void* record, const void* camera, const void* viewport) {
    std::memcpy(static_cast<std::byte*>(record) + 0x20, camera, 0x1E0);
    Put(record, 0x200, Get<Rect>(viewport, 0));
}

constexpr EyeRecordBuilders kBuilders{&SetCamera, &MakeRecord};

// The session of 24 December: near plane 5 cm, the lens of the headset as it was drawn, and the game's own on a 3440 x 1440 screen.
ViewFrustum Eye(double x, float left, float right) { return {{x, 0, 1.6}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .05f, 10000, .0483f, -.0766f, left, right, 0}; }
const ViewFrustum kLeft = Eye(-.032, -.069f, .042f), kRight = Eye(.032, -.042f, .069f);

struct Frame {
    alignas(16) std::array<std::byte, kEyeRecordBytes> record;
    Frame() {
        record.fill(std::byte{0x5A});
        Put(record.data(), 0, 4711u);
        auto own = Eye(0, -.04925f, .04925f);
        own.top = .020616f, own.bottom = -.020616f;
        Put(record.data(), 0x20, own.position);
        Put(record.data(), 0x38, std::array{1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f});
        Put(record.data(), 0x60, std::array{own.near_plane, own.far_plane, own.top, own.bottom, own.left, own.right});
        Put(record.data(), 0x78, 0);
        Put(record.data(), 0x200, Rect{0, 0, 3584, 2016});
        Put(record.data(), 0x898, 1);
        Put(record.data(), 0x89C, 0);
    }
};

ViewFrustum Lens(const void* record) {
    ViewFrustum lens{};
    const auto sides = Get<std::array<float, 6>>(record, 0x60);
    lens.near_plane = sides[0], lens.far_plane = sides[1], lens.top = sides[2], lens.bottom = sides[3], lens.left = sides[4], lens.right = sides[5];
    lens.position = Get<std::array<double, 3>>(record, 0x20);
    return lens;
}

// Where a thing at this tangent beside the axis of the first eye is drawn, and at which tangent whoever reads the picture through `lens` takes it to be.
float Taken(float tangent, const ViewFrustum& drawn, const ViewFrustum& lens) {
    const float place = (tangent * drawn.near_plane - drawn.left) / (drawn.right - drawn.left);
    return (lens.left + place * (lens.right - lens.left)) / lens.near_plane;
}

void PlacesThem() {
    Frame game;
    const auto before = game.record;
    auto wide = kRight;
    wide.left -= wide.right - wide.left;  // what the first eye of a pair draws: the whole target, its own field in the right half
    const auto own = Lens(game.record.data());
    const float step = (Taken(.5f, wide, own) - Taken(-.5f, wide, own));
    Check(std::abs(step - .4437f) < .001f, "with the game's own lens they go less than half as far as the world: his recording has .44");

    grains::Track(game.record.data(), {kRight, false}, kBuilders);
    const grains::View view(game.record.data(), true);
    Check(view.reason() == grains::Reason::Lent && view.get() != game.record.data(), "the first eye is lent for the call");
    const auto lent = Lens(view.get());
    for (const float tangent : {-.8f, 0.f, 1.2f})
        Check(std::abs(Taken(tangent, wide, lent) - tangent) < 1e-5f, "what the first eye drew is taken for what it is, wherever he looks");
    Check(lent.position == kRight.position && lent.top == kRight.top && lent.bottom == kRight.bottom, "from that eye's own place, as high as it sees");
    Check(Get<Rect>(view.get(), 0x200) == Rect{0, 0, 3584, 2016} && Get<int>(view.get(), 0x89C) == 0, "over the whole target, as the first view");
    Check(Get<std::uint32_t>(view.get(), 0) == 4711 && Get<float>(view.get(), 0x14) == Get<float>(before.data(), 0x14), "with the time of the game's own");
    Check(game.record == before, "whose record stays as it is");

    grains::Track(game.record.data(), {kLeft, true}, kBuilders);
    const grains::View alone(game.record.data(), true);
    Check(alone.reason() == grains::Reason::Lent && Lens(alone.get()).left == kLeft.left && Lens(alone.get()).right == kLeft.right &&
          Get<Rect>(alone.get(), 0x200) == Rect{0, 0, 1792, 2016}, "an eye that is drawn alone has the left tile and its own field");
}

void KeepsTheGames() {
    Frame game, other;
    const auto same = [](const void* record, bool pair, grains::Reason why, const char* what) {
        const grains::View view(record, pair);
        Check(view.get() == record && view.reason() == why, what);
    };
    grains::Reset();
    same(game.record.data(), true, grains::Reason::Untracked, "nothing told");
    grains::Track(game.record.data(), {kRight, false}, kBuilders);
    same(game.record.data(), false, grains::Reason::Untracked, "one view on the screen");
    same(nullptr, true, grains::Reason::Untracked, "no view at all");
    same(other.record.data(), true, grains::Reason::Record, "another view of the game");
    Put(game.record.data(), 0, 4712u);
    same(game.record.data(), true, grains::Reason::Stamp, "the next frame, of which nothing was told");
    grains::Track(game.record.data(), {kRight, false}, kBuilders);
    g_builders_work = false;
    same(game.record.data(), true, grains::Reason::Built, "the game refuses the lens");
    g_builders_work = true;
    grains::Track(game.record.data(), {kRight, false}, {});
    same(game.record.data(), true, grains::Reason::Built, "no builders");
    grains::Track(nullptr, {kRight, false}, kBuilders);
    same(game.record.data(), true, grains::Reason::Untracked, "no record told");
}

// A block of the shader's numbers as the game keeps it: how many hold it, its size, what the card has of it, the numbers.
template <std::size_t Size>
struct alignas(16) Block {
    std::int32_t holders = 1;
    std::uint32_t size = Size | 0x80000000;
    std::uint64_t on_card = 0;
    std::array<std::byte, Size> numbers;
    Block() { numbers.fill(std::byte{0x33}); }
    std::uintptr_t Tagged(unsigned place) const { return reinterpret_cast<std::uintptr_t>(this) | place; }
};

// Both eyes of his headset with the target of a pair: 3584 x 2016, the left one in the left half.
struct Draw {
    grains::Point made{3584, 2016, 1.f / 1920 * (16.f / 9) / (3584.f / 2016), 1.f / 1080};
    Block<64> other;
    Block<256> own;
    std::array<std::uintptr_t, 6> set{0x1111, other.Tagged(1), own.Tagged(5), 0, 0x2222, 0x3333};  // the last one is the next draw's
    alignas(16) std::array<std::byte, 0x1180> gpu{};
    Draw(std::int32_t left, std::int32_t right, std::int32_t height = 2016) {
        Put(own.numbers.data(), 0x54, made);
        Put(gpu.data(), 0xD48, set.data());
        Put(gpu.data(), 0x1160, Rect{left, 0, right, height});
    }
    const std::uintptr_t* bound() const { return Get<const std::uintptr_t*>(gpu.data(), 0xD48); }
    bool same(const char* why) {
        const auto before = gpu;
        const grains::DrawPoint point(gpu.data(), made);
        Check(!point.changed() && gpu == before, why);
        return true;
    }
};

void OneWidthForBothEyes() {
    Draw left(0, 1792), right(0, 3584);
    // How many pixels one point covers in the picture it is drawn into: the shader adds it to a place given in parts of the picture.
    const auto pixels = [](const grains::Point& point, float width, float height) { return std::array{point.across * width / 2, point.up * height / 2}; };
    const auto wide = pixels(right.made, 3584, 2016);
    Check(std::abs(wide[0] - wide[1]) < .001f, "as wide as high in the first eye, which the point is made for");
    Check(std::abs(pixels(left.made, 1792, 2016)[0] / wide[0] - .5f) < .001f, "with that same point the left eye draws it half as wide");
    right.same("the first eye keeps the game's numbers");

    const auto before = left.own.numbers;
    {
        const grains::DrawPoint point(left.gpu.data(), left.made);
        Check(point.changed() && left.bound() != left.set.data(), "the left eye gets numbers of its own");
        Check(left.bound()[0] == 0x1111 && left.bound()[1] == left.set[1] && left.bound()[3] == 0 && left.bound()[4] == 0x2222, "all else that the draw binds is the game's");
        Check((left.bound()[2] & 0xF) == 5, "in the same place");
        const auto* block = reinterpret_cast<const std::byte*>(left.bound()[2] & ~std::uintptr_t{0xF});
        const auto drawn = Get<grains::Point>(block, 0x10 + 0x54);
        const auto now = pixels(drawn, 1792, 2016);
        Check(std::abs(now[0] - wide[0]) < .001f && std::abs(now[1] - wide[1]) < .001f, "a grain is as wide and as high as in the right eye");
        Check(drawn.width == 1792 && drawn.height == 2016, "with the size that the game would have given this picture");
        auto rest = before;
        Put(rest.data(), 0x54, drawn);
        Check(Get<std::uint32_t>(block, 4) == (256u | 0x80000000) && std::memcmp(block + 0x10, rest.data(), rest.size()) == 0, "and every other number is kept");
    }
    Check(left.bound() == left.set.data() && left.own.numbers == before, "after the draw the game has its own again, untouched");
}

void LeavesOtherDraws() {
    Draw half(0, 1792, 1008);
    half.same("the first eye in a picture of half the size has the same shape");
    Draw small(0, 896, 1008);
    Check(grains::DrawPoint(small.gpu.data(), small.made).changed(), "and the left one in it does not");
    Draw empty(0, 0);
    empty.same("no picture");
    Draw unlike(0, 1792);
    unlike.made.across *= 1.5f;
    unlike.same("a draw that was not given this point");
    Draw nothing(0, 1792);
    Put(nothing.gpu.data(), 0xD48, std::uintptr_t{0});
    nothing.same("nothing bound");
    Draw huge(0, 1792);
    huge.own.size = 1 << 20;
    huge.same("a block larger than any of theirs");
}

void ReadsWhatWasPrepared() {
    std::array<std::byte, 0x2900> system{};
    const grains::Point point{3584, 2016, .5f, .25f};
    Put(system.data(), 0x2890, point);
    Check(!grains::ReadPrepared(system.data()) && !grains::ReadPrepared(nullptr), "before the game has its counters there is nothing to tell the draws by");
    Put(system.data(), 0x2498, system.data());
    const auto prepared = grains::ReadPrepared(system.data());
    Check(prepared && prepared->counts == system.data() && prepared->point == point, "the counters and the point");
}

}  // namespace

int main() {
    PlacesThem();
    KeepsTheGames();
    OneWidthForBothEyes();
    LeavesOtherDraws();
    ReadsWhatWasPrepared();
}
