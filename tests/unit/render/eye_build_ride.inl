// A broad red sleeve is visible from either side except for a strip
// at the outside and a nearer shield in the eye drawn last. The middle
// remains visible as a motion reference. Five tabs on the fabric move with it.
// A load at the same depth can also start sliding after the third draw.
{
    enum class Fold { Clean, Torn, Swing, Slit, Cargo, Post, Start, ShadedStart };
    bool ok = true;
    for (const bool recovery : {false, true})
    for (const auto mode : {Fold::Clean, Fold::Torn, Fold::Swing, Fold::Slit, Fold::Cargo, Fold::Post, Fold::Start, Fold::ShadedStart}) {
        // The last two intervals match consecutive camera samples during a ride.
        // The other two approximate Present intervals, not measured camera constants.
        const auto when = [recovery](int f) {
            if (f <= 3) return f * kStep;
            if (recovery) return 3 * kStep + (f == 4 ? .013584 : f == 5 ? .0289432 : .0629635);
            return 3 * kStep + (f == 4 ? .032905 : f == 5 ? .046489 : .0618482);
        };
        constexpr double speed = 2.7;
        const double drift = mode == Fold::Swing ? .18 : 0;
        const bool starts = mode == Fold::Start || mode == Fold::ShadedStart;
        const bool independent = mode == Fold::Cargo || mode == Fold::Post || starts;
        const double slide = mode == Fold::Post ? speed : 3.6;
        const auto view = [&](int f, int side) {
            auto a = Eye(f, side);
            a.position[0] = when(f) * speed + (side ? .032 : -.032);
            return a;
        };
        const auto tab = [](double u, double v, bool core) {
            for (int i = 0; i < 5; ++i)
                if (std::abs(u + .835 + .024 * i) < (core ? .027 : .052) &&
                    std::abs(v - .30 + .14 * i) < (core ? .016 : .038)) return true;
            return false;
        };
        build->Restart();
        for (int f = 1; f <= 6; ++f) {
            Drawn game;
            game.frame.drawn = {f % 2 != 0, f == 1 || f % 2 == 0};
            game.frame.eyes = {view(f, 0), view(f, 1)};
            game.frame.seconds = when(f);
            game.frame.serial = static_cast<std::uint32_t>(700 + f);
            const int prior = f <= 2 ? 1 : f - 2;
            std::vector<Pixel> image(2 * kWide * kHigh), depth(2 * kDrawnWide * kDrawnHigh), motion(depth.size());
            for (int side = 0; side < 2; ++side) {
                if (!game.frame.drawn[side]) continue;
                const double elapsed = when(f) - when(prior);
                if (f > 1) game.frame.leads[side] = {view(prior, side), elapsed};
                const UINT tile = f == 1 ? static_cast<UINT>(side) : 0;
                // The same load in slightly dimmer light at its last exposure before sliding.
                const Pixel green = mode == Fold::ShadedStart && f == 3 ? bench::Bytes(17, 196, 17, 255) : kGreen;
                const auto part = [&](double u, double v) {
                    // The shield enters the drawn right view at f6. The tabs
                    // remain outside this frustum even without the shield.
                    if (f == 6 && side && u < .04) return 3;
                    const double left = u + (side ? .064 / kArm : 0);
                    const double since = (when(starts && f < 3 ? 3 : f) - when(5)) / kArm;
                    if (independent && tab(left + slide * since, v, false)) return 2;
                    if (left >= .85 || std::abs(v) >= .50) return 0;
                    if (independent || !tab(left - drift * since, v, false)) return 1;
                    return mode == Fold::Slit ? 0 : 2;
                };
                for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
                    const int layer = part(Across(x, kWide), Down(y, kHigh));
                    image[(2 * y + tile) * kWide + x] = layer == 2 ? green : layer == 1 ? kRed : bench::Bytes(40, 80, 115, 255);
                }
                for (UINT y = 0; y < kDrawnHigh; ++y) for (UINT x = 0; x < kDrawnWide; ++x) {
                    const int layer = part(Across(x, kDrawnWide), Down(y, kDrawnHigh));
                    const auto j = (2 * y + tile) * kDrawnWide + x;
                    const float metres = layer == 3 ? .10f : layer ? kArm : kWall, z = kNear / metres;
                    std::memcpy(&depth[j], &z, sizeof z);
                    double rate = !layer ? speed : layer == 3 ? 0 : -drift;
                    if (layer == 2 && independent) rate = starts && f <= 3 ? 0 : slide;
                    else if (layer == 2 && f == 5 && mode != Fold::Clean) rate = 1.55;
                    const double back = rate * elapsed / (2 * metres);
                    motion[j] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(back / (tile ? -1 : -.5)));
                }
            }
            constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
            game.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kWide, image, D3D12_RESOURCE_STATE_COPY_SOURCE);
            game.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWide, depth, common),
                           gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWide, motion, common), kDrawnWide, kDrawnHigh};
            Must(record(game), "a visible motion reference beside a hidden fold");
        }
        const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const auto motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned seen = 0, wrong = 0, slip = 0;
        for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
            const double step = drift * (when(6) - when(5)) / kArm;
            const double source = Across(x, kWide) - step;
            if (!tab(source, Down(y, kHigh), true) || (drift && source < -.925)) continue;
            ++seen;
            const auto pixel = image[2 * y * kWide + x];
            const auto r = bench::Channel(pixel, 0), g = bench::Channel(pixel, 1);
            if (mode == Fold::Slit) { wrong += r > 165 || g > 170; continue; }
            if (independent) {
                Must(!tab(source + slide * (when(6) - when(5)) / kArm, Down(y, kHigh), false), "the green piece has left");
                wrong += g > 170;
                continue;
            }
            wrong += r > 60 || g < 180;
            const auto j = (2 * (y * kDrawnHigh / kHigh)) * kDrawnWide + x * kDrawnWide / kWide;
            const auto dx = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[j]));
            slip += std::abs(dx - step) * .5 * kWide > .5;
        }
        const char* name = mode == Fold::Clean ? "clean" : mode == Fold::Torn ? "torn" : mode == Fold::Swing ? "swing" :
                           mode == Fold::Slit ? "slit" : mode == Fold::Post ? "post" : mode == Fold::Start ? "accelerating" :
                           mode == Fold::ShadedStart ? "accelerating in shade" : "cargo";
        std::printf("visible reference, %s, %s: %u of %u wrong, %u slipping\n",
                    recovery ? "recovery" : "short", name, wrong, seen, slip);
        ok = ok && seen > 85 && !wrong && !slip;
    }
    Check(ok, "a hidden fold keeps its own motion, an independent object leaves no copy");
}

// A near patterned patch in the right eye only. If its last motion sample
// says "world" or is unusable, treating it as stationary takes it out of
// the picture as the camera accelerates. Check stationary posts too, even
// one with an identical neighbour in the same part of the older eye.
{
    enum class Guide { Valid, World, Rejected, Post, Twin, Fleeting };
    const auto camera = [](int f, int side) {
        auto view = Eye(f, side);
        view.position[0] = -.03 * f - .04 * std::max(f - 5, 0) + (side ? .032 : -.032);
        return view;
    };
    const auto stamp = [](int f) {  // synthetic last intervals close to the 755..758 Present trace
        return f <= 3 ? f * kStep : 3 * kStep + (f == 4 ? .016178 : f == 5 ? .049696 : .084429);
    };
    bool valid = true;
    for (const auto guide : {Guide::Valid, Guide::World, Guide::Rejected, Guide::Post, Guide::Twin, Guide::Fleeting}) {
        const bool rider = guide == Guide::Valid || guide == Guide::World || guide == Guide::Rejected;
        build->Restart();
        for (int f = 1; f <= 6; ++f) {
            const int old = f <= 2 ? 1 : f - 2;
            Drawn game;
            game.frame.drawn = {f == 1 || f % 2 == 0, f % 2 != 0};
            game.frame.serial = static_cast<std::uint32_t>(200 + f);
            game.frame.seconds = stamp(f);
            game.frame.eyes = {camera(f, 0), camera(f, 1)};
            std::vector<Pixel> image(2 * kWide * kHigh), depth(2 * kDrawnWide * kDrawnHigh), motion(depth.size());
            for (int eye = 0; eye < 2; ++eye) {
                if (!game.frame.drawn[eye]) continue;
                if (f > 1) game.frame.leads[eye] = {camera(old, eye), stamp(f) - stamp(old)};
                const UINT tile = f == 1 ? static_cast<UINT>(eye) : 0;
                const double here = camera(f, eye).position[0], travel = here - camera(old, eye).position[0];
                const double centre = camera(rider ? f : 5, 1).position[0] + .85 * kArm;
                const auto patch = [&](double u, double v) {
                    if (guide == Guide::Fleeting && f != 5) return false;
                    const double dx = here + u * kArm - centre;
                    return std::abs(v) < .4 && (std::abs(dx) < .02 || (guide == Guide::Twin && std::abs(dx - .06) < .02));
                };
                for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
                    const double u = Across(x, kWide), v = Down(y, kHigh);
                    const auto cloth = (u < .85) == (v < 0) ? kRed : kGreen;
                    image[(2 * y + tile) * kWide + x] = patch(u, v) ? cloth : bench::Bytes(40, 80, 115, 255);
                }
                for (UINT y = 0; y < kDrawnHigh; ++y) for (UINT x = 0; x < kDrawnWide; ++x) {
                    const auto i = (2 * y + tile) * kDrawnWide + x;
                    const bool close = patch(Across(x, kDrawnWide), Down(y, kDrawnHigh));
                    const float metres = close ? kArm : kWall, z = kNear / metres;
                    std::memcpy(&depth[i], &z, sizeof z);
                    double shift = travel / (2 * metres);
                    if (close && rider && (f != 5 || guide == Guide::Valid)) shift = 0;
                    if (close && f == 5 && guide == Guide::Rejected) shift = 4;
                    motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(shift / (tile ? -1 : -.5)));
                }
            }
            constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
            game.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kWide, image, D3D12_RESOURCE_STATE_COPY_SOURCE);
            game.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWide, depth, shared),
                           gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWide, motion, shared), kDrawnWide, kDrawnHigh};
            Must(record(game), "a ride with a missed motion sample");
        }
        const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const auto motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
        unsigned tested = 0, lost = 0, slipped = 0;
        for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
            const double u = Across(x, kWide), v = Down(y, kHigh);
            if (std::abs(u - .85) > .052 || std::abs(u - .85) < .015 || std::abs(v) > .30 || std::abs(v) < .05) continue;
            ++tested;
            const auto pixel = image[(y * 2 + 1) * kWide + x];
            const auto red = bench::Channel(pixel, 0), green = bench::Channel(pixel, 1);
            if (!rider) { lost += red > 175 || green > 205; continue; }
            lost += ((u < .85) == (v < 0)) ? red < 180 || green > 60 : green < 180 || red > 60;
            const auto j = (y * kDrawnHigh / kHigh * 2 + 1) * kDrawnWide + x * kDrawnWide / kWide;
            const auto dx = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[j]));
            slipped += std::abs(dx) * kWide > .5;
        }
        const char* const name = guide == Guide::Valid ? "valid" : guide == Guide::World ? "world" :
                                 guide == Guide::Rejected ? "rejected" : guide == Guide::Post ? "post" :
                                 guide == Guide::Twin ? "twin posts" : "fleeting";
        std::printf("outer right, %s: %u of %u wrong, %u slipping\n", name, lost, tested, slipped);
        valid = valid && tested > 450 && !lost && !slipped;
    }
    Check(valid, "the outer cloth keeps its pattern on a missed step without keeping a passing post");
}

// The right eye is drawn last. Reconstruct the left without an arm pose.
// A seam 25 cm away swings behind a strap 11 cm away. Both previous left views
// see it. Analytic input vectors bypass the game and SkyMotion.
// Vary only the occluder, the swing and the time between pictures.
{
    bool intact = true;
    for (const bool uneven : {false, true}) {
        // Synthetic timing. The last three deltas approximate Present intervals
        // in 835..838, not measured times of the camera constants.
        const auto when = [uneven](int frame) {
            if (!uneven || frame <= 3) return frame * kStep;
            return 3 * kStep + (frame == 4 ? .034579 : frame == 5 ? .069066 : .086053);
        };
        // A fixed post and an object travelling against the camera leave the centre.
        // A slower object goes out of the left edge. Its speed relative to the
        // camera is in the swing range, but no occluder confirms the prediction.
        enum class Path { Post, Against, Edge, Slow, Fast };
        for (const auto path : {Path::Post, Path::Against, Path::Edge, Path::Slow, Path::Fast})
        for (const bool covered : {false, true}) {
            const bool edge = path == Path::Edge;
            if (edge && covered) continue;
            const bool rider = path == Path::Slow || path == Path::Fast;
            const double rate = edge ? .57 : path == Path::Post ? 0. : path == Path::Against ? -.33 : path == Path::Slow ? .18 : .33;
            build->Restart();
            const auto seam = [&](int frame) {
                if (rider) return EyeAt(frame, 0) + rate * (when(frame) - when(6));
                return EyeAt(5, 0) - (edge ? .84 * kArm : 0.) + rate * (when(frame) - when(5));
            };
            for (int frame = 1; frame <= 6; ++frame) {
                const int prior = frame <= 2 ? 1 : frame - 2;
                Drawn game;
                game.frame.drawn = {frame % 2 != 0, frame == 1 || frame % 2 == 0};
                game.frame.serial = static_cast<std::uint32_t>(100 + frame);
                game.frame.seconds = when(frame);
                game.frame.eyes = {Eye(frame, 0), Eye(frame, 1)};
                std::vector<Pixel> image(2 * kWide * kHigh), depth(2 * kDrawnWide * kDrawnHigh), motion(depth.size());
                for (int eye = 0; eye < 2; ++eye) {
                    if (!game.frame.drawn[eye]) continue;
                    if (frame > 1) game.frame.leads[eye] = {Eye(prior, eye), when(frame) - when(prior)};
                    const UINT tile = frame == 1 ? static_cast<UINT>(eye) : 0;
                    const auto point = [&](double u, double v) -> Point {
                        const double camera = EyeAt(frame, eye);
                        // The strap spans +/- .14 in the right view, centred on the seam at frame six.
                        const double x = camera + .11 * u;
                        if (covered && (rider || frame == 6) && std::abs(x - EyeAt(frame, 1) + .11 * .064 / kArm) < .11 * .14)
                            return {false, true, x, .11 * v, .11};
                        const double offset = camera + u * kArm - seam(frame);
                        if (std::abs(offset) < .025 && std::abs(v) < .40)
                            return {false, true, camera + u * kArm, v * kArm, kArm, false, (offset < 0) == (v < 0)};
                        return {false, false, camera + u * kWall, v * kWall, kWall};
                    };
                    for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x)
                        image[(2 * y + tile) * kWide + x] = Color(point(Across(x, kWide), Down(y, kHigh)));
                    for (UINT y = 0; y < kDrawnHigh; ++y) for (UINT x = 0; x < kDrawnWide; ++x) {
                        const auto i = (2 * y + tile) * kDrawnWide + x;
                        const auto u = Across(x, kDrawnWide);
                        const auto at = point(u, Down(y, kDrawnHigh));
                        const float z = static_cast<float>(kNear / at.away);
                        std::memcpy(&depth[i], &z, sizeof z);
                        const double dx = !at.arm ? 0 : at.away == .11 ? EyeAt(frame, eye) - EyeAt(prior, eye) : seam(frame) - seam(prior);
                        const double then = (at.x - dx - EyeAt(prior, eye)) / at.away;
                        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>((then - u) / (tile ? -2 : -1)));
                    }
                }
                constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
                game.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kWide, image, D3D12_RESOURCE_STATE_COPY_SOURCE);
                game.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWide, depth, shared),
                               gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWide, motion, shared), kDrawnWide, kDrawnHigh};
                Must(record(game), "a drawn right eye and a swinging left sleeve");
            }
            const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            unsigned tested = 0, lost = 0;
            for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
                const double u = Across(x, kWide), v = Down(y, kHigh);
                if (std::abs(v) < .06 || std::abs(v) > .30) continue;
                if (edge ? u < -.91 || u > -.83 : std::abs(u) < .025 || std::abs(u) > .070) continue;
                ++tested;
                const auto pixel = image[(2 * y) * kWide + x];
                const auto red = bench::Channel(pixel, 0), green = bench::Channel(pixel, 1);
                if (!rider) lost += red > 180 || green > 210;
                else lost += ((u < 0) == (v < 0)) ? red < 180 || green > 60 : green < 180 || red > 60;
            }
            std::printf("left %s, %s, %.2f m/s, %s: %u of %u wrong\n",
                        rider ? "sleeve" : edge ? "passing object" : path == Path::Post ? "post" : "opposing object",
                        uneven ? "uneven" : "steady", rate, covered ? "covered" : "visible", lost, tested);
            intact = intact && tested > 500 && (rider ? lost < tested / 100 : !lost);
        }
    }
    Check(intact, "a swinging seam survives while independent objects leave no copies");
}

// A seam on a close sleeve swings outwards as the vehicle accelerates.
// Its previous two pictures are the only views of it. Its motion is relative to the rider.
for (const double drift : {.006, .011, .014}) {
    g_drift = drift;
    build->Restart();
    for (int frame = 1; frame <= 6; ++frame) {
        const bool filling = frame == 1;
        Must(record(Draw(gpu, frame, filling || frame % 2 == 0, frame % 2 == 1, filling ? 0 : frame == 2 ? 1 : 2)), "a frame with a moving seam");
    }
    const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    unsigned tested = 0, lost = 0, trail = 0;
    for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
        const double u = Across(x, kWide), v = Down(y, kHigh);
        const double gap = std::abs(u - .82);
        if (std::abs(v) > .35 || std::abs(v) < .06 || gap < .028 || (gap > .12 && gap < .22)) continue;
        const auto pixel = picture[(y * 2 + 1) * kWide + x];
        const auto red = bench::Channel(pixel, 0), green = bench::Channel(pixel, 1);
        if (gap > .12) {
            if (u > .2 && (red > 175 || green > 210)) ++trail;
            continue;
        }
        ++tested;
        lost += ((u < .82) == (v < 0)) ? red < 180 || green > 60 : green < 180 || red > 60;
    }
    std::printf("seam at %.2f m/s: %u of %u lost, %u echoes\n", drift / kStep, lost, tested, trail);
    Check(tested > 1000 && lost < tested / 100 && trail < 4, "a moving seam stays with the passenger");
}
g_drift = 0;

// The other eye cannot see through his gear. The two right-eye draws show
// whether the surface beside the strap rides with him or is a post going by.
g_covered = true;
for (const bool carried : {false, true}) {
    g_carried = carried;
    build->Restart();
    for (int frame = 1; frame <= 6; ++frame) {
        const bool first = frame == 1;
        Must(record(Draw(gpu, frame, first || frame % 2 == 0, frame % 2 == 1, first ? 0 : frame == 2 ? 1 : 2)), "a strap over a moving seam");
    }
    const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    unsigned tested = 0, lost = 0, echoes = 0;
    for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
        const double u = Across(x, kWide), v = Down(y, kHigh);
        if (std::abs(v) < .06 || std::abs(v) > .33 || std::abs(u) < .025 || std::abs(u) > .075) continue;
        ++tested;
        const auto pixel = picture[(y * 2 + 1) * kWide + x];
        const auto red = bench::Channel(pixel, 0), green = bench::Channel(pixel, 1);
        if (!carried) echoes += red > 180 || green > 210;
        else lost += ((u < 0) == (v < 0)) ? red < 180 || green > 60 : green < 180 || red > 60;
    }
    std::printf("behind strap, %s: %u of %u lost, %u echoes\n", carried ? "sleeve" : "post", lost, tested, echoes);
    Check(tested > 500 && !lost && !echoes, "a strap in one eye does not break the moving seam or carry the post along");
}
g_covered = false;

// A ride averaging six metres a second: in two frames his knee passes the world by more than half of the picture, and stays where it is before him.
g_scene = Scene::Ride;
build->Restart();
Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
for (int frame = 2; frame <= 7; ++frame) {
    const bool twice = frame == 7;  // the first pair after a single eye
    Must(record(Draw(gpu, frame, twice || frame % 2 == 0, twice || frame % 2 == 1, twice || frame == 2 ? 1 : 2)) && !made.given, "a frame of the ride");
    const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST), motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
    for (int side = 0; side < 2; ++side) {
        const double u = (side ? -.032 : .032) / kArm;
        unsigned lost = 0, left = 0;
        for (int across = -3; across <= 3; ++across) {
            const auto at = [&](UINT width) { return static_cast<UINT>((u + .1 * across + 1) / 2 * width); };
            const auto is = picture[(kHigh * 3 / 4 * 2 + static_cast<UINT>(side)) * kWide + at(kWide)];
            lost += bench::Channel(is, 1) < 180 || bench::Channel(is, 0) > 60 || bench::Channel(is, 2) > 60;
            const auto way = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[(kDrawnHigh * 3 / 4 * 2 + static_cast<UINT>(side)) * kDrawnWide + at(kDrawnWide)]));
            left += std::abs(way * (side ? -1. : -.5)) * kWide > .5;
        }
        if (lost || left) std::printf("ride, frame %d, eye %d: %u of 7 places lost, %u left behind\n", frame, side, lost, left);
        Check(!lost, "his knee is whole on a ride");
        Check(!left, "and goes along with him");
    }
}
