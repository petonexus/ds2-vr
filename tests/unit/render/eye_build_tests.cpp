// The eye that the game did not draw, on software D3D12: a square that moves before a wall, the head going aside, the eyes drawn in turn.
// Then what is right before the eyes: a sleeve that comes in over the lower edge, two that part, a knee on a ride, and a tilted slab like a gun.
// And a ledge that goes on past the edge of the picture, a cuff one side of which only the right eye sees, and a strand of light in the air.
// Then a figure a metre before a wall, with the soft outline that a drawn picture has, a wall with the sky over it, and a board in which a slot opens.
// Last his arm, which rests and then swings, where hardly anybody but the made eye sees it.
#include "eye_build_scene.h"

namespace {

// How many of a hundred pixels of this eye are far from what it would have been, a strip at its outer side left out: nobody saw that.
// `clear`: only of those whose neighbours all show the same thing: an outline that is off by less than a pixel does not count.
double Wrong(const std::vector<Pixel>& pair, int frame, int side, bool clear = false) {
    constexpr UINT kStrip = 8;
    const auto beside = [&](UINT x, UINT y, bool square) {
        for (int i = 0; i < 9; ++i)
            if (Seen(frame, side, Across(x + static_cast<UINT>(i % 3) - 1, kWide), Down(y + static_cast<UINT>(i / 3) - 1, kHigh)).square != square) return true;
        return false;
    };
    unsigned wrong = 0, all = 0;
    for (UINT y = 0; y < kHigh; ++y) {
        for (UINT x = side ? 0 : kStrip; x < (side ? kWide - kStrip : kWide); ++x) {
            const auto seen = Seen(frame, side, Across(x, kWide), Down(y, kHigh));
            const auto is = pair[(y * 2 + static_cast<UINT>(side)) * kWide + x], should = Color(seen);
            int most = 0;
            for (unsigned i = 0; i < 3; ++i) most = std::max(most, std::abs(static_cast<int>(bench::Channel(is, i)) - static_cast<int>(bench::Channel(should, i))));
            wrong += most > 30 && !(clear && beside(x, y, seen.square)), ++all;
        }
    }
    return 100. * wrong / all;
}

#include "eye_build_detail.inl"

// How many of a hundred pixels of his arm are not what is there, in the made right eye, after it swung. A strip below is left out: nobody saw what came in there.
double Swing(bench::Gpu& gpu, render::EyeBuild& build, ID3D12Resource* pair, auto&& told) {
    std::string error;
    render::EyeBuild::Made made;
    unsigned all = 0, wrong = 0;
    build.Restart();
    for (int frame = 1; frame <= 6; ++frame) {
        auto game = Draw(gpu, frame, frame == 1 || frame % 2 == 0, frame % 2 == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2);
        game.frame.limbs[1] = told(frame);
        Must(build.Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair, made, error), "a frame with his arm");
        gpu.Finish();
        if (frame < 4 || frame % 2) continue;
        const auto picture = gpu.Read(pair, D3D12_RESOURCE_STATE_COPY_DEST);
        for (UINT y = 1; y + 24 < kHigh; ++y)
            for (UINT x = 1; x + 1 < kWide; ++x) {
                const auto at = Seen(frame, 1, Across(x, kWide), Down(y, kHigh));
                bool clear = at.arm;  // no edge near it
                for (UINT i = 0; i < 9 && clear; ++i) {
                    const auto next = Seen(frame, 1, Across(x + i % 3 - 1, kWide), Down(y + i / 3 - 1, kHigh));
                    clear = next.arm && next.band == at.band;
                }
                if (!clear) continue;
                const auto is = picture[(y * 2 + 1) * kWide + x];
                ++all, wrong += std::abs(static_cast<int>(bench::Channel(is, at.band ? 0 : 1)) - 230) > 60;
            }
    }
    return 100. * wrong / all;
}
void HisArmIsKnown(bench::Gpu& gpu, render::EyeBuild& build, ID3D12Resource* pair) {
    using Told = std::optional<core::LimbPose>;
    g_scene = Scene::Arm;
    const auto known = [](int frame) -> Told { return ArmPose(frame); };
    const auto nothing = [](int) -> Told { return {}; };
    const double with = Swing(gpu, build, pair, known), without = Swing(gpu, build, pair, nothing);
    std::printf("an arm that begins to swing: %.1f %% of it wrong, %.1f %% when nobody says how it went\n", with, without);
    Check(with < 2 && without > 8, "what only the made eye sees of his arm goes the way that is known");
    g_aside = .13;
    // The pose of another picture: it stands 10 cm beside the arm that the drawn eye sees.
    const auto off = [](int frame) -> Told {
        auto pose = ArmPose(frame);
        if (frame % 2 == 0) for (auto& joint : pose.joints) joint[0] -= .1;
        return pose;
    };
    const double seen = Swing(gpu, build, pair, known), guessed = Swing(gpu, build, pair, nothing), wrong = Swing(gpu, build, pair, off);
    std::printf("in view of both eyes: %.1f %%, %.1f %% guessed, %.1f %% with a pose of another picture\n", seen, guessed, wrong);
    Check(seen < 2 && seen <= guessed, "where both eyes see it nothing is lost");
    Check(std::abs(wrong - guessed) < .3, "a pose that the drawn eye looks past counts for nothing");
    g_aside = 0;
}

}  // namespace

int main() {
    bench::Gpu gpu;
    std::string error;
    const auto build = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, error);
    Must(build != nullptr, "the passes are made");
    // 58 bytes per output pixel, excluding the textures and the fixed 128 KiB tile table.
    std::printf("eye buffers: %llu bytes for %u x %u\n", build->BufferBytes(), kWide, kHigh);
    Check(build->BufferBytes() <= UINT64{58} * kWide * kHigh + 128 * 1024, "the two passes reuse their temporary buffers");
    Check(build->Fits(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh) && !build->Fits(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh + 1), "it knows its size");
    const auto pair = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    render::EyeBuild::Made made;
    const auto record = [&](const Drawn& drawn) {
        const bool done = build->Record(gpu.list.Get(), drawn.picture.Get(), drawn.motion, drawn.frame, pair.Get(), made, error);
        gpu.Finish();
        return done;
    };

    Check(!record(Draw(gpu, 0, true, false, 0)) && !error.empty(), "an eye that was never drawn is not made up");
    Check(!made.motion_failed && !made.motion.depth && !made.motion.motion, "no motion allocation before there is a second eye");
    {
        auto first = Draw(gpu, 1, true, true, 0);
        first.frame.paired = true;
        Must(record(first) && made.given && !made.motion.depth, "a complete input starts the history without motion storage");
        auto cut = Draw(gpu, 2, true, false, 1);
        cut.frame.eyes[0].position[0] += 6;
        Check(!record(cut) && !made.motion_failed && !made.motion.depth && !made.motion.motion,
              "a camera cut invalidates the other eye before the maker requests motion storage");
    }

    const auto both = Draw(gpu, 1, true, true, 0);
    Must(record(both), "a frame with both eyes");
    Check(gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == gpu.Read(both.picture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE), "a pair that the game drew stays as it is");

    // From here on one eye a frame, the left one first. Its own last picture is one frame old at first, and two from then on.
    for (int frame = 2; frame < 7; ++frame) {
        const int drawn_side = frame % 2, made_side = 1 - drawn_side;
        const auto drawn = Draw(gpu, frame, drawn_side == 0, drawn_side == 1, frame == 2 ? 1 : 2);
        Must(record(drawn), "a frame with one eye");
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const double wrong = Wrong(picture, frame, made_side);
        std::printf("frame %d, eye %d: %.2f %% wrong\n", frame, made_side, wrong);
        Check(wrong < 1, "the made eye looks as if the game had drawn it");
        Check(Wrong(picture, frame, drawn_side) == 0, "the drawn eye stands on its own side");

        const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON), motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        const UINT w = made.motion.width, h = made.motion.height;
        Must(w == kDrawnWide && h == kDrawnHigh, "the depth and the motion are as fine as the game's");
        const auto game = gpu.Read(drawn.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned other = 0;
        for (UINT i = 0; i < w * h; ++i) {
            float is, was;
            std::memcpy(&is, &depth[i / w * w * 2 + static_cast<UINT>(drawn_side) * w + i % w], 4), std::memcpy(&was, &game[i / w * w * 2 + i % w], 4);
            other += std::abs(is / was - 1) > 1e-3f;
        }
        Check(!other, "the drawn eye keeps every edge of its depth");
        for (int side = 0; side < 2; ++side) {
            // The middle of the square, and the wall above it.
            for (const double v : {0., .5}) {
                const double u = (SquareAt(frame) - EyeAt(frame, side)) / kClose;
                const auto x = static_cast<UINT>((u + 1) / 2 * w), y = static_cast<UINT>((1 - v / kUp) / 2 * h);
                const auto at = Seen(frame, side, Across(x, w), Down(y, h));
                const auto i = (y * 2 + static_cast<UINT>(side)) * w + x;
                float over;
                std::memcpy(&over, &depth[i], 4);
                const double way = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[i])) * (side ? -1. : -.5);
                const double should = PlaceBefore(at, frame, frame - 1, side) - (x + .5) / w;
                if (std::abs(kNear / over - at.away) > .03 * at.away || std::abs(way - should) * kWide > .5)
                    std::printf("eye %d %s: %.3f m for %.3f, moved %.2f px for %.2f\n", side, at.square ? "square" : "wall", kNear / over, at.away, way * kWide, should * kWide);
                Check(std::abs(kNear / over - at.away) <= .03 * at.away, "both eyes have their depth");
                Check(std::abs(way - should) * kWide <= .5, "both eyes have the way back to the frame before");
            }
        }
    }
    build->Restart();
    Check(!record(Draw(gpu, 7, false, true, 2)), "after a restart both eyes are needed again");

    // Two pairs with both eyes: what the game wrote for the second one stands, and one eye goes on from there.
    Must(record(Draw(gpu, 1, true, true, 0)) && !made.given, "the first pair has no pair before it");
    auto second = Draw(gpu, 2, true, true, 1);
    second.frame.paired = true;
    made = {};
    Must(record(second), "a second frame with both eyes");
    Check(made.given && !made.motion.depth && !made.motion.motion, "the game's own motion is not worked out again");
    Check(gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == gpu.Read(second.picture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE), "nor its picture changed");
    Must(record(Draw(gpu, 3, false, true, 1)) && !made.given, "a frame with one eye after them");
    Check(Wrong(gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST), 3, 0) < 1, "whose other eye is made as ever");

    // One eye alone is drawn larger than both. The first change of the size makes room for all of it, and later ones take none.
    made = {};
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 4> rooms;
    for (int i = 0; i < 4; ++i) {
        auto drawn = Draw(gpu, 4 + i, i % 2 == 0, i % 2 == 1, 1);
        if (i % 2 == 0) drawn.motion.width -= 16;
        Must(record(drawn) && made.motion.width == drawn.motion.width, "a frame of another drawn size");
        rooms[i] = made.motion.depth;
    }
    Check(rooms[0] != rooms[1] && rooms[1]->GetDesc().Width == kWide * 2 && rooms[2] == rooms[1] && rooms[3] == rooms[1], "goes where the larger one went");

    // And an eye that is drawn wider than its picture, after narrower ones and before them. What is told of the pair is never wider than the picture.
    build->Restart(), made = {};
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    for (int frame = 2; frame < 8; ++frame) {
        const UINT wide = frame < 4 ? kDrawnWide : frame < 6 ? kWide * 5 / 4 : frame < 7 ? kWide * 3 / 2 : kDrawnWide;
        const int side = frame % 2;
        Must(record(Draw(gpu, frame, side == 0, side == 1, frame == 2 ? 1 : 2, wide)), "a frame with one eye, of any width");
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        std::printf("frame %d, %u wide: %.2f %% wrong\n", frame, wide, Wrong(picture, frame, 1 - side));
        Check(Wrong(picture, frame, 1 - side) < 1 && Wrong(picture, frame, side) == 0, "the made eye is as good after a wide one");
        const UINT w = made.motion.width, row = static_cast<UINT>(made.motion.depth->GetDesc().Width);
        Must(w == std::min(wide, kWide) && made.motion.height == kDrawnHigh, "its depth is as fine as was drawn, up to the picture");
        const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned off = 0;
        for (int eye = 0; eye < 2; ++eye)
            for (UINT y = 0; y < kDrawnHigh; ++y)
                for (UINT x = 8; x < w - 8; ++x) {
                    float over;
                    std::memcpy(&over, &depth[y * row + static_cast<UINT>(eye) * w + x], 4);
                    off += std::abs(kNear / over / Seen(frame, eye, Across(x, w), Down(y, kDrawnHigh)).away - 1) > .1;
                }
        Check(off < w * kDrawnHigh / 50, "and lies where the eyes saw it");
    }
    made = {};  // (what follows reads rows of the drawn size)

    // The right eye is made in the even frames, and the frames before showed neither the lower end of the sleeve nor the wall between the two.
    unsigned crossed = 0, missing = 0;
    for (const auto scene : {Scene::Sleeve, Scene::Parting, Scene::Sleeves}) {
        g_scene = scene;
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
        for (int frame = 2; frame <= kParts; ++frame) Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const double wrong = Wrong(picture, kParts, 1);
        std::printf("%s: %.2f %% wrong\n", scene == Scene::Sleeve ? "sleeve" : scene == Scene::Sleeves ? "distinct sleeves" : "two sleeves", wrong);
        if (scene == Scene::Sleeves) {
            const auto x = static_cast<UINT>((.85 + 1) / 2 * kWide);
            for (UINT y = kHigh - 6; y < kHigh; ++y)
                for (UINT u = x - 5; u <= x + 5; ++u) {
                    const auto pixel = picture[(y * 2 + 1) * kWide + u];
                    crossed += bench::Channel(pixel, 0) > 150;
                    missing += bench::Channel(pixel, 1) < 180;
                }
            std::printf("right sleeve at the bottom: %u pixels from the left sleeve, %u missing\n", crossed, missing);
        } else if (scene == Scene::Sleeve) {
            const auto x = static_cast<UINT>((.85 + 1) / 2 * kWide);
            for (const UINT y : {kHigh - 30, kHigh - 8, kHigh - 1})
                Check(bench::Channel(picture[(y * 2 + 1) * kWide + x], 1) > 180, "a sleeve goes on past the edge that cut it off");
        } else {
            const auto x = static_cast<UINT>((-.032 / kArm + 1) / 2 * kWide);  // the middle of the gap for the right eye
            const auto is = picture[(kHigh / 2 * 2 + 1) * kWide + x];
            Check(bench::Channel(is, 1) < 185 && bench::Channel(is, 0) < 60, "between two sleeves lies the wall");
        }
        Check(wrong < 2.5, "and the rest of the eye is whole");
    }

    // The right eye is made. Of the ledge neither the left eye nor its own last picture shows the outermost five pixels.
    g_scene = Scene::Ledge;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    for (int frame = 2; frame < 5; ++frame) Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
    {
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        unsigned lost = 0;
        for (UINT y = kHigh / 2 + 4; y < kHigh; ++y)
            for (UINT x = kWide - 8; x < kWide; ++x) lost += bench::Channel(picture[(y * 2 + 1) * kWide + x], 0) < 180;
        std::printf("ledge: %u pixels of the wall at the edge\n", lost);
        Check(!lost, "a ledge goes on to the edge of the picture, and not the wall behind it");
    }

    // The board accelerates before the wrists have identified the pose. The left eye sees no part of the right
    // sleeve. At the same depth, a post standing on the ground must not stick to the passenger.
    g_scene = Scene::Passenger;
    for (const int test : {0, 1, 2}) {
        const bool carried = test != 0, calibrated = test == 1;
        g_carried = carried;
        build->Restart();
        for (int frame = 1; frame <= 6; ++frame) {
            auto game = Draw(gpu, frame, frame == 1 || frame % 2 == 0, frame % 2 == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2);
            if (calibrated) {
                auto arm = ArmPose(0);
                for (auto& joint : arm.joints) joint[0] += EyeAt(frame, 0) - EyeAt(0, 0);
                game.frame.limbs[1] = arm;
            }
            Must(record(game), "a frame as the board accelerates");
        }
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const auto motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned tested = 0, lost = 0, slipped = 0;
        for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
            const double u = Across(x, kWide), v = Down(y, kHigh);
            if (std::abs(u - .85) > .04 || std::abs(v) > .30 || std::abs(v) < .05) continue;
            ++tested;
            const auto pixel = picture[(y * 2 + 1) * kWide + x];
            const auto red = bench::Channel(pixel, 0), green = bench::Channel(pixel, 1);
            lost += carried ? (v > 0 ? red < 180 || green > 60 : green < 180 || red > 60) : red > 180 || green > 200;
            if (!carried) continue;
            const auto i = (y * kDrawnHigh / kHigh * 2 + 1) * kDrawnWide + x * kDrawnWide / kWide;
            const auto dx = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[i]));
            slipped += std::abs(dx) * kWide > .5;
        }
        std::printf("accelerating, %s: %u of %u wrong, %u slipping\n",
                    !carried ? "post" : calibrated ? "sleeve with pose" : "sleeve without pose", lost, tested, slipped);
        Check(tested > 500 && !lost && !slipped, "only what rides with the board stays fixed in the outer strip");
    }
    #include "eye_build_shadow.inl"
    #include "eye_build_shade_rim.inl"
    #include "eye_build_shade_soft.inl"
    #include "eye_build_shade_gap.inl"
    #include "eye_build_ride.inl"

    // The outline of a slab that lies askew: in the made eye as fine as the depth that the game wrote, not as the points that it is made from.
    g_scene = Scene::Slab;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    double worst = 0, bent = 0;
    for (int frame = 2; frame < 8; ++frame) {
        Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
        const int side = frame % 2 == 0;
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        std::printf("slab, frame %d: %.3f %% of the picture wrong, %.3f %% clear of the outline\n", frame, Wrong(picture, frame, side), Wrong(picture, frame, side, true));
        worst = std::max(worst, Wrong(picture, frame, side, true));
        const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned off = 0;
        for (UINT y = 0; y < kDrawnHigh; ++y) {
            for (UINT x = 8; x < kDrawnWide - 8; ++x) {
                float over;
                std::memcpy(&over, &depth[(y * 2 + static_cast<UINT>(side)) * kDrawnWide + x], 4);
                off += std::abs(kNear / over / Seen(frame, side, Across(x, kDrawnWide), Down(y, kDrawnHigh)).away - 1) > .1;
            }
        }
        bent = std::max(bent, 100. * off / (kDrawnWide * kDrawnHigh));
    }
    std::printf("slab: %.3f %% of the picture wrong, %.3f %% of its depth\n", worst, bent);
    Check(worst < .8 && bent < .55, "the depth of a slab has a straight outline in the made eye");

    // The side of the cuff belongs to the right eye alone: the wall never shows through it, and it never lies on the wall beside the cuff in the left one.
    g_scene = Scene::Cuff;
    for (const double reach : {0., .004, -.004}) {
        g_reach = reach;
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
        unsigned through = 0, past = 0;
        for (int frame = 2; frame < 8; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
            const int side = frame % 2 == 0;
            const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            for (UINT y = 1; y + 1 < kHigh; ++y) {
                for (UINT x = 8; x < kWide - 8; ++x) {
                    int arm = 0;
                    for (UINT i = 0; i < 9; ++i) arm += Seen(frame, side, Across(x + i % 3 - 1, kWide), Down(y + i / 3 - 1, kHigh)).arm;
                    const bool shown = bench::Channel(picture[(y * 2 + static_cast<UINT>(side)) * kWide + x], 1) > 205;
                    through += arm == 9 && !shown, past += arm == 0 && shown;
                }
            }
        }
        std::printf("cuff, %.0f mm a frame: the wall in %u of its pixels, %u of them on the wall\n", reach * 1000, through, past);
        Check(through < 40 && past < 140, "a cuff has all of its side in the eye that sees it, and none in the other one");
    }
    // No translation or velocity, and no arm pose. In frames 4 and 5 the same left-eye pixels
    // are available from the last picture. Changing the blue material's depth alone tests the rim.
    unsigned lostWeave45 = 0, seenWeave45 = 0;
    for (const auto geometry : {Weave45::Flush, Weave45::Reveal, Weave45::Cover, Weave45::Rim}) {
        g_weave45 = geometry;
        build->Restart();
        for (int frame = 1; frame <= 5; ++frame)
            Must(record(Draw(gpu, frame, frame == 1 || !(frame % 2), frame % 2 == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2)), "the belt in front of stationary eyes");
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const bool shared = geometry == Weave45::Reveal || geometry == Weave45::Cover;
        const UINT start = shared ? 104 : 38, stop = shared ? 124 : 42;
        unsigned wrong = 0, other = 0, interior = 0;
        for (UINT y = 32; y < kHigh - 32; ++y) {
            for (UINT x = start; x < stop; ++x) {
                const Pixel px = picture[2 * y * kWide + x], target = Shown(5, 0, x, y);
                other += (bench::Channel(px, 2) > 120) != (bench::Channel(target, 2) > 120);
                wrong += std::abs(static_cast<int>(bench::Channel(px, 0)) - static_cast<int>(bench::Channel(target, 0))) > 12;
            }
            if (!shared) for (UINT x = 8; x < 30; ++x)
                interior += std::abs(static_cast<int>(bench::Channel(picture[2 * y * kWide + x], 0)) - static_cast<int>(bench::Channel(Shown(5, 0, x, y), 0))) > 12;
        }
        const UINT count = (stop - start) * (kHigh - 64);
        std::printf("belt %u: %u/%u texture, %u material, %u interior\n", static_cast<unsigned>(geometry), wrong, count, other, interior);
        if (shared) Check(!other, "a freshly visible surface takes precedence over the old material");
        else {
            Check(!interior, "the inner part of the belt keeps its weave");
            if (geometry == Weave45::Flush) Check(!wrong && !other, "the two colours alone do not spoil the weave");
            else lostWeave45 = wrong + other, seenWeave45 = count;
        }
    }
    // A narrow bright thread cannot be trusted from just one visit or from two stale pictures.
    // Keep geometry and pose unchanged so that only the age and agreement of the two pictures vary.
    g_weave45 = Weave45::Rim;
    g_markBelt = true;
    for (const bool old : {false, true}) {
        build->Restart();
        g_oldBelt = old;
        for (int frame = 1; frame <= 5; ++frame) {
            auto game = Draw(gpu, frame, frame == 1 || !(frame % 2), frame % 2 == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2);
            if (old && frame == 5) game.frame.seconds += .1;
            Must(record(game), "short and stale threads at the belt edge");
        }
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        unsigned stale = 0;
        for (UINT y = 32; y < kHigh - 32; ++y)
            for (UINT x = 39; x <= 40; ++x)
                stale += bench::Channel(picture[2 * y * kWide + x], 0) > 200;
        std::printf("belt, %s: %u stale thread pixels\n", old ? "late" : "one visit", stale);
        Check(!stale, "a single old picture or a stale pair cannot supply the texture of an uncertain edge");
    }
    g_markBelt = g_oldBelt = false;
    g_weave45 = Weave45::Off;
    Check(seenWeave45 && lostWeave45 * 100 < seenWeave45, "the belt retains its visible texture beside the nearer sleeve");
    #include "eye_build_light.inl"
    // The same soft outline against a wall and against the sky. The game writes an exact zero for the sky.
    for (const auto scene : {Scene::Figure, Scene::Skyline}) {
        g_scene = scene;
        std::array<unsigned, 2> dashes{}, thin{};
        for (const bool keeps : {false, true}) {
            build->KeepEdges(keeps);
            build->Restart();
            Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
            for (int frame = 2; frame < 8; ++frame) {
                Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
                const int side = frame % 2 == 0;
                const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
                for (UINT y = 8; y + 8 < kHigh; ++y) {
                    for (UINT x = 40; x < kWide - 40; ++x) {
                        int figure = 0;
                        for (int i = 0; i < 21; ++i) figure += Seen(frame, side, Across(x + i % 7 - 3., kWide), Down(y + static_cast<UINT>(i / 7) - 1, kHigh)).away == kFigure;
                        const unsigned red = bench::Channel(picture[(y * 2 + static_cast<UINT>(side)) * kWide + x], 0);
                        dashes[keeps] += !figure && red > 60, thin[keeps] += figure == 21 && red < 180;
                    }
                }
            }
        }
        std::printf("figure against %s: %u pixels of its outline by themselves, %u without the rule; %u and %u of it lost\n", scene == Scene::Figure ? "wall" : "sky", dashes[1], dashes[0], thin[1], thin[0]);
        Check(dashes[0] > 200 && dashes[1] < dashes[0] / 5, "the outline of a figure is not seen a second time on the background beside it");
        Check(thin[1] <= thin[0] + 20, "and the figure is as whole as without the rule");
    }
    Check(!crossed && !missing, "the right sleeve keeps its own colour at the bottom");
    Check(traces[0] > 1000 && traces[1] < 40, "the strand leaves no fainter copy against the wall");
    // The sky of the made eye has no depth where that is asked, as in what the game writes. The wall under it keeps its own.
    g_scene = Scene::Sky;
    for (const bool bare : {false, true}) {
        build->ClearSky(bare);
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
        for (int frame = 2; frame < 6; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
            const UINT side = frame % 2 == 0, w = made.motion.width, row = static_cast<UINT>(made.motion.depth->GetDesc().Width);
            const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON);
            unsigned nothing = 0, sky = 0, lost = 0;
            for (UINT y = 0; y < kDrawnHigh; ++y) {
                if (y + 3 > kDrawnHigh / 2 && y < kDrawnHigh / 2 + 3) continue;  // the edge between the two
                for (UINT x = 0; x < w; ++x) {
                    float over;
                    std::memcpy(&over, &depth[y * row + side * w + x], 4);
                    if (y < kDrawnHigh / 2) ++sky, nothing += over == 0;
                    else lost += !(over > .9f * kNear / kWall);
                }
            }
            Check(nothing == (bare ? sky : 0), "the made eye's sky has no depth, and only where that is asked");
            Check(!lost, "and the wall under it keeps its own");
        }
    }
    build->ClearSky(false);
    // The right eye is made as the slot opens. Nobody saw the wall behind it, so it is painted from the wall above the board, and beside it in the row
    // stands the board. As far as the wall, and with the way of the wall, is it only where that is asked.
    g_scene = Scene::Slot;
    for (const bool own : {false, true}) {
        build->FillWithOwnDepth(own);
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
        for (int frame = 2; frame <= kParts; ++frame) Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON), motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        const UINT w = made.motion.width, row = static_cast<UINT>(made.motion.depth->GetDesc().Width);
        const float away = own ? kWall : kBoard;
        const double way = .05 / away / 2;  // to the right in the frame before, from which the head came
        unsigned board = 0, other = 0, wrong = 0;
        for (int down = 0; down < 5; ++down) {
            for (int across = -2; across <= 2; ++across) {
                const double u = -.25 + .02 * across, v = .03 * down;  // the middle of the slot for the right eye
                const auto x = static_cast<UINT>((u + 1) / 2 * kWide), y = static_cast<UINT>((1 - v / kUp) / 2 * kHigh);
                const auto at = static_cast<UINT>((1 - v / kUp) / 2 * made.motion.height) * row + w + static_cast<UINT>((u + 1) / 2 * w);
                board += bench::Channel(picture[(y * 2 + 1) * kWide + x], 0) > 60;
                float over;
                std::memcpy(&over, &depth[at], 4);
                other += std::abs(over * away / kNear - 1) > .1f;
                const auto is = -DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[at]));
                wrong += std::abs(is - way) > .001;
            }
        }
        std::printf("slot, depth of %s: %u of 25 places with the board's colour, %u at another depth, %u with another way\n", own ? "the colour" : "the row", board, other, wrong);
        Check(!board, "behind a slot lies the wall");
        Check(!other, own ? "as far as the wall" : "as far as the board, until R41");
        Check(!wrong, "and it goes past the head as what stands there");
    }
    build->FillWithOwnDepth(false);
    HisArmIsKnown(gpu, *build, pair.Get());
    WallDetail(gpu, *build, pair.Get());
    g_scene = Scene::Cuff;
    for (const Parts& parts : {Parts{"the whole eye", {{{0, 0, 1, 1}, {0, 0, 1, 1}}}}, Parts{"what the headset is shown of it", {{{0, 0, .8125f, 1}, {.1875f, 0, .8125f, 1}}}}})
        for (const bool with_last : {true, false}) TheDetailIsLent(gpu, parts, with_last);
    return 0;
}
