// The road moves across the view. The rider's shadow stays beside him, or the same dark mark
// travels with the road. Its paint always goes past, including where the road lies in shade.
namespace crossing {

struct Point {
    float z;
    unsigned red;
    bool dark, stripe;
};

Point At(int eye, int x, int y, float way, float ahead, bool stain, bool paint) {
    const float down = (static_cast<float>(y) + .5f - kHeight / 2) / (kEye / 2);
    if (down < .125f) return {kWall, 190, false, false};
    const float depth = 1 / down, z = stain ? depth + ahead : depth;
    const float across = ((static_cast<float>(x) + .5f) * (2.f / kEye) - 1) * depth + (eye ? .032f : -.032f);
    const float ground = across + way, d = stain ? ground : across;
    const bool arm = z < 2.55f && std::abs(d - .12f * (2.55f - z)) < .14f;
    const bool palm = z >= 2.49f && z < 3.04f && std::abs(d) < .25f;
    const bool thumb = z > 2.57f && z < 2.94f && std::abs(d + .2f + .45f * (z - 2.57f)) < .066f;
    const bool fingers = z >= 3.03f && z < 3.62f - std::abs(d) &&
        (std::abs(d + .18f) < .045f || std::abs(d + .06f) < .045f ||
         std::abs(d - .06f) < .045f || std::abs(d - .18f) < .045f);
    const bool dark = arm || palm || thumb || fingers;
    const auto grain = static_cast<unsigned>(std::floor((ground + 50) * 4) * 7 + std::floor((depth + ahead) * 4) * 13) % 8;
    return {depth, (dark ? 80u : 190u) + grain, dark, paint && std::abs(ground - .24f) < .16f};
}

struct Count {
    unsigned core = 0, lost = 0, echoes = 0, half = 0, paint = 0, stripe = 0, fingers = 0;
};

void CheckAcross(bench::Gpu& gpu, float ahead = 0) {
    bool enough = true, ground = true, mark = true, shade = true, edge = true;
    for (const auto direction : {1.f, -1.f}) for (const bool stain : {true, false}) for (const bool paint : {true, false}) {
        // A diagonal crossing also brings the ground closer, so the motion radiates from a point off centre.
        const float ride = direction * (ahead ? .36f : .42f);
        const auto draw = [&](float part) {
            return Paint(gpu, [=](int eye, int x, int y) {
                const auto p = At(eye, x, y, part * ride, part * ahead, stain, paint);
                const auto c = bench::Bytes(p.red, p.stripe ? p.red / 2 : p.red, p.red, 255);
                const float dx = static_cast<float>(x) + .5f - kEye / 2, dy = static_cast<float>(y) + .5f - kHeight / 2;
                if (p.z == kWall) return Spot{c, p.z, 0};
                return Spot{c, p.z, (dx * ahead - ride * (kEye / 2)) / (p.z + ahead), dy * ahead / (p.z + ahead)};
            });
        };
        const auto a = draw(0), b = draw(1);
        Body body;
        body.walked = ride, body.ridden = ahead;
        // At 90 Hz and 30 pairs/s the clock can predict one third of a tick,
        // then 60% or one full tick beyond the newest pair. Check the same
        // shadow, ground mark and paint at these phases on a diagonal too.
        for (const float phase : {1 / 3.f, .5f, 2 / 3.f, 10 / 9.f, 1.2f, 1.33f}) {
            if (ahead ? !paint : phase > 1 && phase < 1.33f) continue;
            const auto pair = Between(gpu, a, b, 0, phase, 0, .6, {}, {}, body);
            Count c;
            for (int eye = 0; eye < 2; ++eye) for (int y = 0; y < static_cast<int>(kHeight); ++y)
                for (int x = 12; x < static_cast<int>(kEye) - 12; ++x) {
                    const auto at = [&](int i, int j) { return At(eye, x + i, y + j, phase * ride, phase * ahead, stain, paint); };
                    const auto p = at(0, 0);
                    if (p.z > 4 || p.z < 1.75f) continue;
                    const auto pixel = pair[static_cast<std::size_t>(2 * y + eye) * kEye + static_cast<unsigned>(x)];
                    const unsigned r = bench::Channel(pixel, 0), g = bench::Channel(pixel, 1);
                    if (at(-1, 0).stripe == p.stripe && at(1, 0).stripe == p.stripe) {
                        c.paint += p.stripe;
                        c.stripe += (4 * g < 3 * r) != p.stripe;
                    }
                    if (p.z >= 3.03f) { c.fingers += (r < 135) != p.dark; continue; }
                    if (at(-1, 0).dark != p.dark || at(1, 0).dark != p.dark ||
                        at(0, -1).dark != p.dark || at(0, 1).dark != p.dark) continue;
                    c.core += p.dark;
                    c.lost += p.dark && r >= 135;
                    c.echoes += !p.dark && r < 135;
                    c.half += r > 105 && r < 165;
                }
            std::printf("%s %.2f %s %s %.3f core %u lost %u echoes %u half %u stripe %u/%u fingers %u\n",
                        ahead ? "DIAGONAL" : "CROSS45", ride, stain ? "stain" : "shadow", paint ? "paint" : "bare", phase,
                        c.core, c.lost, c.echoes, c.half, c.stripe, c.paint, c.fingers);
            enough &= c.core >= 360 && (!paint || c.paint >= 300);
            ground &= !stain || (ahead ? 32 * (c.lost + c.echoes) <= c.core : !(c.lost || c.echoes || c.half || c.stripe));
            mark &= 16 * c.stripe <= c.paint;
            shade &= 16 * (c.lost + c.echoes) <= c.core;
            edge &= 6 * c.half <= c.core;
        }
    }
    Must(enough, "both the projected arm and the ground paint are in view");
    Check(ground, "a painted arm and the stripe move with the road");
    Check(mark, "the road keeps its own paint even under the arm");
    Check(shade, "the projected palm and wrist stay beside the board");
    Check(edge, "one clean silhouette throughout the crossing");
}

}  // namespace crossing
