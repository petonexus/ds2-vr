// A hand that turns over between two pairs, on software D3D12: four upright fingers beside each other, whose way is known exactly for every moment.
#include "frame_warp_bench.h"

#include "core/pose.h"

namespace {

constexpr float kGrip = .3f, kFinger = .017f, kApart = .045f, kTurns = .84f;  // metres, and radians from one pair to the next: 48 degrees
constexpr float kSleeve = .4f;           // of the turn: what the sleeve makes of it, under the wrist
constexpr int kWristRow = 48 + 22;       // 8 cm under the grip, where the rows are 3.75 mm apart
constexpr Pixel kGlove = bench::Bytes(20, 20, 20, 255), kGround = bench::Bytes(200, 170, 130, 255);

core::Quat About(float angle) { return {0, std::sin(angle / 2), 0, std::cos(angle / 2)}; }

// What the pixel shows with the hand turned by so much: how far away it is and where on the hand, as the hand rests. None: the ground.
struct Seen {
    bool glove = false;
    core::Vec3 at{};
};
Seen Look(int x, float angle) {
    const core::Vec3 grip{0, 0, -kGrip}, way{(static_cast<float>(x) + .5f) / (kEye / 2.f) - 1, 0, -1};
    Seen seen;
    float nearest = 100;
    for (int finger = 0; finger < 4; ++finger) {
        const auto middle = grip + core::Rotate(About(angle), {(static_cast<float>(finger) - 1.5f) * kApart, 0, 0});
        const float a = core::Dot(way, way), b = core::Dot(way, middle), c = core::Dot(middle, middle) - kFinger * kFinger, d = b * b - a * c;
        if (d < 0 || (b - std::sqrt(d)) / a >= nearest) continue;
        nearest = (b - std::sqrt(d)) / a;
        seen = {true, way * nearest};
    }
    return seen;
}
// The hand as the game draws it, which came to `angle` by `turned` since the pair before.
Drawn Fingers(bench::Gpu& gpu, float angle, float turned, bool sleeve = false) {
    std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
    for (std::size_t i = 0; i < picture.size(); ++i) {
        const int x = static_cast<int>(i % kEye);
        const float share = sleeve && static_cast<int>(i / (kEye * 2)) >= kWristRow ? kSleeve : 1;
        const auto seen = Look(x, angle * share);
        const core::Vec3 grip{0, 0, -kGrip}, was = grip + core::Rotate(About(-turned * share), seen.at - grip);
        const float came = seen.glove ? static_cast<float>(x) + .5f - (was.x / -was.z + 1) * (kEye / 2.f) : 0, near_over = kNear / (seen.glove ? -seen.at.z : 4);
        picture[i] = seen.glove ? kGlove : kGround;
        std::memcpy(&depth[i], &near_over, 4);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-came / kEye / (i / kEye % 2 ? -1.f : -.5f));
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight}};
}

Body Hand(float told, bool fingers, std::size_t side) {
    Body body;
    body.at.hands[side] = {0, 0, -kGrip};
    body.at.hands[1 - side] = {9, 9, 9};
    body.at.hands_turn[side] = {0, -told, 0};
    if (fingers) body.at.fingers[side] = {0, 1, 0};
    return body;
}

// How many pixels of a row in the middle are glove where the ground belongs or the other way round, a pixel at each edge aside, for a controller that says
// it turned by `told`: the sum over three moments between the pairs.
int Wrong(bench::Gpu& gpu, float told, std::size_t side = 0) {
    const auto body = Hand(told, false, side);
    const auto before = Fingers(gpu, .1f, kTurns), newest = Fingers(gpu, .1f + kTurns, kTurns);
    int wrong = 0;
    for (const float part : {.25f, .5f, .75f}) {
        const auto made = Between(gpu, before, newest, 0, part, 0, 1, {}, {}, body);
        for (int x = 4; x < static_cast<int>(kEye) - 4; ++x) {
            const float angle = .1f + kTurns * part;
            const bool glove = Look(x, angle).glove, shown = bench::Channel(made[kHeight / 2 * kEye * 2 + static_cast<std::size_t>(x)], 0) < 110;
            wrong += glove != shown && Look(x - 1, angle).glove == glove && Look(x + 1, angle).glove == glove;
        }
    }
    return wrong;
}

// The same under the wrist, in the rows of a sleeve that turns less than the hand. `fingers`: whether the mod says where they point.
int WrongSleeve(bench::Gpu& gpu, float told, bool fingers, std::size_t side = 0) {
    const auto body = Hand(told, fingers, side);
    const auto before = Fingers(gpu, .1f, kTurns, true), newest = Fingers(gpu, .1f + kTurns, kTurns, true);
    int wrong = 0;
    for (const float part : {.33f, .67f}) {
        const auto made = Between(gpu, before, newest, 0, part, 0, 1, {}, {}, body);
        for (int y = kWristRow + 2; y < static_cast<int>(kHeight); ++y)
            for (int x = 4; x < static_cast<int>(kEye) - 4; ++x) {
                const float angle = (.1f + kTurns * part) * kSleeve;
                const bool cloth = Look(x, angle).glove, shown = bench::Channel(made[static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x)], 0) < 110;
                wrong += cloth != shown && Look(x - 1, angle).glove == cloth && Look(x + 1, angle).glove == cloth;
            }
    }
    return wrong;
}

}  // namespace

int main() {
    bench::Gpu gpu;
    const int with = Wrong(gpu, kTurns), near_it = Wrong(gpu, kTurns + .07f), without = Wrong(gpu, 0), other = Wrong(gpu, -kTurns);
    std::printf("of a hand that turns over, %d pixels are wrong by its own way, %d where the controller is 4 degrees off, %d without it, %d where it says another turn\n", with, near_it,
                without, other);
    Check(without >= 4, "on straight lines this hand loses parts of its fingers, which is what the rest is held against");
    Check(with <= 2, "between two pairs a hand that turns over has all its fingers, with the ground between them");
    Check(near_it <= 6, "also where the hand is not held quite as the controller");
    Check(other == without, "a controller that says something else than the game changes nothing");
    const int cloth = WrongSleeve(gpu, 0, false), flung = WrongSleeve(gpu, kTurns, false), kept = WrongSleeve(gpu, kTurns, true);
    std::printf("of a sleeve that turns less, %d pixels are wrong without the hand's way, %d with it, %d where the wrist is known\n", cloth, flung, kept);
    Check(kept <= cloth, "a sleeve does not go with the hand: it is no worse than without its way");
    Check(Wrong(gpu, kTurns, 1) == with, "the same rotation in the other hand slot keeps the same fingers");
    Check(WrongSleeve(gpu, kTurns, false, 1) == flung && WrongSleeve(gpu, kTurns, true, 1) == kept,
          "the other hand's finger direction also separates the cuff from the glove");
    return 0;
}
