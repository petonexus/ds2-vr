// His shadow on the ground beside him: the ground stands and says so, and the dark on it goes on by `came` pixels from pair to pair.
// Mixed, a row has that many half dark pixels.
constexpr int kShade = 60;
int ShadeEnds(int y) { return y / 12 % 2 ? 4 : 0; }  // (its edge has corners)
Drawn Shade(bench::Gpu& gpu, int at) {
    return Paint(gpu, [&](int, int x, int y) {
        const auto grain = static_cast<unsigned>((x * 7 + y * 13) % 8);
        return x < at + ShadeEnds(y) ? Spot{bench::Bytes(80 + grain, 95 + grain, 110 + grain, 255), 2, 0} : Spot{bench::Bytes(190 + grain, 190 + grain, 180 + grain, 255), 2, 0};
    });
}
void ShadeThatGoes(bench::Gpu& gpu, int came) {
    const auto a = Shade(gpu, kShade), b = Shade(gpu, kShade + came);
    for (const float part : {1 / 3.f, 2 / 3.f}) {
        const auto made = Between(gpu, a, b, 0, part);
        const float edge = kShade + part * static_cast<float>(came);
        unsigned both = 0, off = 0;
        for (UINT y = 8; y < kHeight - 8; ++y)
            for (UINT x = 0; x < kEye * 2; ++x) {
                const auto is = static_cast<int>(bench::Channel(made[y * kEye * 2 + x], 0));
                const float beyond = static_cast<float>(x % kEye) - edge - static_cast<float>(ShadeEnds(static_cast<int>(y)));
                both += is > 105 && is < 175;
                off += std::abs(beyond) > 4 && (is > 140) != (beyond > 0);
            }
        const unsigned rows = 2 * (kHeight - 16);
        std::printf("a shadow that goes %d over the ground, at %.2f: %.1f pixels a row between dark and light, %.1f on the wrong side\n", came, part, double(both) / rows, double(off) / rows);
        Check(2 * both < static_cast<unsigned>(came) * rows, "a shadow's edge is one edge in a made picture, not two half ones");
        Check(12 * off < static_cast<unsigned>(came) * rows, "and it stands between where the two pairs show it");
    }
}

// He rides over level ground, his eye a metre above it, 0.42 m from pair to pair. His shadow before him keeps its place in the view while the ground goes
// by under it, or the dark is a stain that ends so many metres before where he was, and comes at him with the ground. A green stripe across the ground,
// which red does not show, goes with it in either case.
constexpr float kRidden = .42f, kStain = 2.6f + kRidden, kStripe = 2.3f + kRidden, kStripeWide = .35f;
constexpr int kShadowTop = 78, kShadowWide = 24;
struct OnGround { float away, across; bool dark, stripe; };
std::optional<OnGround> GroundAt(int x, int y, float way, bool stain) {
    const float down = (static_cast<float>(y) + .5f - kHeight / 2) / (kEye / 2), across = (static_cast<float>(x) + .5f - kEye / 2) / (kEye / 2);
    if (down < 1 / 8.f) return {};
    const float away = 1 / down;  // (metres)
    const bool shadow = y >= kShadowTop && std::abs(across) < static_cast<float>(kShadowWide) / (kEye / 2);
    return OnGround{away, across * away, stain ? std::abs(across * away) < .5f && away + way < kStain : shadow, away + way > kStripe && away + way < kStripe + kStripeWide};
}
Drawn Ridden(bench::Gpu& gpu, float way, bool stain) {
    return Paint(gpu, [=](int, int x, int y) {
        const auto at = GroundAt(x, y, way, stain);
        if (!at) return Spot{bench::Bytes(120, 120, 120, 255), kWall, 0};
        const float came = (1 - at->away / (at->away + kRidden)) * (kEye / 2) / at->away;
        const auto grain = static_cast<unsigned>(std::floor((at->across + 50) * 4) * 7 + std::floor((at->away + way) * 4) * 13) % 8;
        const unsigned light = (at->dark ? 80 : 190) + grain;
        return Spot{bench::Bytes(light, at->stripe ? light / 2 : light, light, 255), at->away, at->across * came, came};
    });
}
// In both eyes: the pixels of the dark, and of the stripe, that are wrong, and the longest row of wrong ones in the dark.
std::array<unsigned, 3> RiddenOff(bench::Gpu& gpu, float part, bool stain) {
    Body body;
    body.ridden = kRidden;
    const auto made = Between(gpu, Ridden(gpu, 0, stain), Ridden(gpu, kRidden, stain), 0, part, 0, 1, {}, {}, body);
    std::array<unsigned, 3> off{};
    for (int y = kHeight / 2 + 12; y < static_cast<int>(kHeight); ++y)
        for (int x = 0, row = 0; x < static_cast<int>(kEye) * 2; ++x) {
            const auto is = made[static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x)];
            const auto at = GroundAt(x % static_cast<int>(kEye), y, part * kRidden, stain);
            const bool wrong = (bench::Channel(is, 0) < 135) != at->dark;
            off[0] += wrong, off[1] += (4 * bench::Channel(is, 1) < 3 * bench::Channel(is, 0)) != at->stripe;
            row = wrong && x != static_cast<int>(kEye) ? row + 1 : wrong;
            off[2] = std::max(off[2], static_cast<unsigned>(row));
        }
    return off;
}
void ShadowOnARide(bench::Gpu& gpu) {
    const std::atomic<double> as_before{0};
    for (const float part : {1 / 3.f, 2 / 3.f}) {
        render::FrameWarp::ride = &as_before;
        const auto old = RiddenOff(gpu, part, false), stained = RiddenOff(gpu, part, true);
        render::FrameWarp::ride = nullptr;
        const auto off = RiddenOff(gpu, part, false), stain = RiddenOff(gpu, part, true);
        std::printf("his shadow on a fast ride, at %.2f: %u pixels wrong, %u in a row, and %u of the stripe; without the ride %u, %u and %u. A stain: %u and %u, without %u and %u\n",
                    part, off[0], off[2], off[1], old[0], old[2], old[1], stain[0], stain[1], stained[0], stained[1]);
        Check(off[0] <= 110 && off[2] <= 24, "a shadow that stays in the view while the ground goes by stays in a made picture too");
        Check(old[0] >= 2 * off[0], "and it is what he rode that tells");
        Check(stain[0] <= stained[0] + 20, "but a stain goes along with the ground");
        Check(off[1] <= old[1] && stain[1] <= stained[1] + 20, "and so does a stripe across it, under the shadow too");
    }
}
