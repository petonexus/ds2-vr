    // Narrow twigs against open sky. The other eye sees them between pixels. After a still interval a gust carries
    // them six pixels to the right per pair, then the sky is empty. A retained silhouette must go with them.
    g_twigs = true;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    unsigned solid = 0, missingTwigs = 0, outside = 0, stayed = 0;
    unsigned blown = 0, lostInWind = 0, besideInWind = 0, atExit = 0;
    double widest = 0;
    unsigned skySamples = 0, skyShifted = 0;
    for (int frame = 2; frame <= 11; ++frame) {
        Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame of the tree");
        if (frame < 6) continue;
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        const int side = frame % 2 == 0;
        double got = 0, want = 0;
        unsigned dark = 0, lost = 0, dirt = 0;
        for (UINT y = 8; y < kHigh - 8; ++y) for (UINT x = 12; x < kWide - 12; ++x) {
            const double edge = Twig(frame, EyeAt(frame, side) + Across(x, kWide) * kTree, Down(y, kHigh) * kTree);
            const auto blue = bench::Channel(picture[(2 * y + static_cast<UINT>(side)) * kWide + x], 2);
            const double other = Twig(frame, EyeAt(frame, 1 - side) + Across(x, kWide) * kTree, Down(y, kHigh) * kTree);
            if (std::min(edge, other) >= 2 && std::min(edge, other) < 5) {
                const auto red = bench::Channel(picture[(2 * y + static_cast<UINT>(side)) * kWide + x], 0);
                const auto skyRed = bench::Channel(Shown(frame, side, x, y), 0);
                ++skySamples;
                skyShifted += std::abs(static_cast<int>(red) - static_cast<int>(skyRed)) > 12;
            }
            if (edge < 2) {
                got += std::clamp((240. - blue) / 200., 0., 1.);
                want += std::clamp(.5 - edge, 0., 1.);
            }
            dark += edge <= -.5;
            lost += edge <= -.5 && blue > 140;
            dirt += edge >= 2 && blue < 185;
        }
        std::printf("twigs %d: %u solid, %u lost, %u stray\n", frame, dark, lost, dirt);
        if (frame <= 7) solid += dark, missingTwigs += lost, outside += dirt;
        if (frame == 8 || frame == 9) blown += dark, lostInWind += lost, besideInWind += dirt;
        if (want > 0) {
            std::printf("twigs coverage %d: %.1f for %.1f\n", frame, got, want);
            widest = std::max(widest, std::abs(got / want - 1));
        }
        if (frame == 10) atExit = dirt;
        if (frame == 11) stayed = dirt;
    }
    std::printf("clouds: %u of %u open sky pixels moved\n", skyShifted, skySamples);
    Check(skySamples > 5000 && skyShifted * 100 < skySamples, "a cloud visible in both eyes stays behind the moving twigs");
    Check(!atExit, "no twigs left on the first empty sky");
    Check(blown > 2000 && lostInWind * 100 < blown && besideInWind * 100 < blown, "a gust carries the twigs, with no old outline left behind");
    Check(widest < .07, "the projected twigs neither grow nor shrink in coverage");
    Check(solid > 2000 && !stayed, "the empty sky is clear after each eye saw the twigs leave");
    Check(missingTwigs * 100 < solid && outside * 100 < solid, "the made eye keeps narrow branches against the sky without a second outline");
    g_twigs = false;
    // A strand has another place in each eye and the depth of the wall behind it: where the made eye saw it last it stays. One that only just
    // came is known from the drawn eye alone, and is taken from there as everything is.
    g_scene = Scene::Strand;
    std::array<unsigned, 2> traces{};
    for (const bool own : {false, true}) {
        build->PreferOwn(own);
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
        unsigned lost = 0, beside = 0, flash = 0, faint = 0;
        for (int frame = 2; frame <= kFlash; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
            const int side = frame % 2 == 0;
            const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            for (UINT y = 8; y + 8 < kHigh && frame > 4; ++y) {
                for (UINT x = 8; x < kWide - 8; ++x) {
                    const bool shown = bench::Channel(picture[(y * 2 + static_cast<UINT>(side)) * kWide + x], 1) > 205;
                    if (x > kWide * 5 / 8) { flash += frame == kFlash && shown; continue; }
                    int light = 0;
                    for (UINT i = 0; i < 5; ++i) light += Seen(frame, side, Across(x + i - 2, kWide), 0).light;
                    lost += Seen(frame, side, Across(x, kWide), 0).light && !shown, beside += !light && shown;
                    // A fraction of the strand can follow the other eye without ever crossing the brightness threshold.
                    const unsigned green = bench::Channel(picture[(y * 2 + static_cast<UINT>(side)) * kWide + x], 1);
                    const unsigned wall = bench::Channel(Shown(frame, side, x, y), 1);
                    faint += !light && green > wall + 20;
                }
            }
        }
        std::printf("strand, its own place %s: %u pixels of it lost, %u beside it, %u of the new one, %u bright traces\n", own ? "asked" : "not asked", lost, beside, flash, faint);
        traces[own] = faint;
        Check(own ? lost < 300 && beside < 40 : lost > 1000 && beside > 1000, "a strand of light stays where each eye sees it");
        Check(flash > kHigh - 16, "and one that only just came is there at once");
    }
    // It brightens, then goes out. A second stroke about 6.5 pixels away would be the first one projected at the wall.
    g_pulse = true;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    unsigned brighter = 0, changed = 0;
    unsigned missingRows = 0, extraRows = 0, doubleRows = 0, afterRows = 0;
    for (int frame = 2; frame <= kFlash + 1; ++frame) {
        Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame with one eye");
        if (frame < 6 || frame == kFlash) continue;  // on the last frame both eyes have seen the light go out
        const int side = frame % 2 == 0;
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        for (UINT y = 8; y + 8 < kHigh; ++y) {
            if (frame == 6) {
                const auto row = (y * 2 + static_cast<UINT>(side)) * kWide;
                const auto wall = picture[row + 80];
                brighter += bench::Channel(wall, 2) > bench::Channel(wall, 0) + 165;
                bool amber = false;
                for (UINT x = 168; x < 200; ++x) amber = amber || bench::Channel(picture[row + x], 0) > bench::Channel(picture[row + x], 2) + 120;
                changed += amber;
            }
            bool primary = false, copy = false;
            for (UINT x = kWide / 2 - 16; x < kWide / 2 + 16; ++x) {
                const auto pixel = picture[(y * 2 + static_cast<UINT>(side)) * kWide + x];
                if (bench::Channel(pixel, 2) <= bench::Channel(pixel, 0) + 65) continue;
                const double away = FromStroke(frame, side, x);
                primary = primary || away < 1.5, copy = copy || away > 4;
            }
            if (frame < kFlash) missingRows += !primary, extraRows += copy, doubleRows += primary && copy;
            else afterRows += primary || copy;
        }
    }
    g_pulse = false;
    std::printf("pulsing stroke: %u missing rows, %u displaced (%u with both), %u after it went out\n", missingRows, extraRows, doubleRows, afterRows);
    Check(brighter == kHigh - 16 && changed == kHigh - 16, "an illuminated wall and a change of hue update at once");
    Check(!missingRows && !extraRows && !afterRows, "one brightening stroke stays intact and at its own place until it goes out");
    // A panel drifting behind a bright stroke. The game reports the same motion for the light and the moving sign.
    g_panel = true;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
    unsigned lostStem = 0, copies = 0, lostSign = 0, trails = 0, amberRows = 0, lingering = 0;
    unsigned steadyRows = 0, movingRows = 0;
    for (int frame = 2; frame <= kFlash + 1; ++frame) {
        Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a frame of the panel");
        if (frame < 6 || frame == kFlash) continue;
        const int side = frame % 2 == 0;
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        if (frame < kFlash) {
            const auto velocity = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
            const UINT width = made.motion.width, height = made.motion.height;
            const auto pitch = static_cast<UINT>(made.motion.motion->GetDesc().Width);
            const auto drift = [&](bool on) {
                const double u = .5 - EyeAt(frame, side) / (2 * (on ? kPanel : kLight)) + (on ? PanelAt(frame) / kWide : 0);
                const UINT i = (on ? 3 * height / 4 : height / 4) * pitch + static_cast<UINT>(side) * width + static_cast<UINT>(u * width);
                return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(velocity[i])) * (side ? -1. : -.5) * kWide;
            };
            std::printf("panel %d: light %.3f px, sign %.3f px\n", frame, drift(false), drift(true));
            steadyRows += std::abs(drift(false)) < .5;
            movingRows += std::abs(drift(true) + 5) < .5;
        }
        for (UINT y = 8; y + 8 < kHigh; ++y) {
            if (y >= kHigh / 2 - 4 && y < kHigh / 2 + 4) continue;
            const bool on = y >= kHigh / 2;
            bool here = false, other = false, amber = false;
            for (UINT x = 80; x < 176; ++x) {
                const auto px = picture[(2 * y + static_cast<UINT>(side)) * kWide + x];
                const double pos = (EyeAt(frame, side) / (on ? kPanel : kLight) + Across(x, kWide)) * (.5 * kWide);
                amber = amber || (std::abs(pos - 36) < 2 && bench::Channel(px, 0) > bench::Channel(px, 2) + 120);
                if (bench::Channel(px, 2) <= 110) continue;
                const double d = std::abs(pos - (on ? PanelAt(frame) : 0));
                here = here || d < 1.5;
                other = other || d > 4;
            }
            if (frame > kFlash) lingering += here || other || amber;
            else if (on) lostSign += !here, trails += other, amberRows += frame == 8 && amber;
            else lostStem += !here, copies += other;
        }
    }
    g_panel = false;
    std::printf("moving panel: stem %u lost, %u displaced, sign %u lost, %u trails, %u flashes, %u lingering\n",
                lostStem, copies, lostSign, trails, amberRows, lingering);
    Check(!lostSign && !trails && amberRows == kHigh / 2 - 12 && !lingering, "a moving sign follows its panel, and a fresh lamp is immediate");
    Check(!lostStem && !copies, "the light before a moving panel stays at its own place in both eyes");
    Check(steadyRows == 4 && movingRows == 4, "only the moving sign inherits the panel motion");
    // A lean shifts the virtual stroke by just over two pixels against the wall between visits of one eye.
    // The elbow is inclined. Count even a single displaced bright pixel in a row and a real new narrow stroke.
    g_panel = g_leanPanel = true;
    build->Restart();
    Must(record(Draw(gpu, 1, true, true, 0)), "both eyes before a lean");
    unsigned absent = 0, duplicate = 0, fresh = 0, dark = 0, moving = 0;
    for (int frame = 2; frame <= 9; ++frame) {
        Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "a lean past the panel");
        if (frame < 6) continue;
        const int side = frame % 2 == 0;
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        for (UINT y = 8; y < kHigh / 2 - 4; ++y) {
            unsigned lit = 0;
            bool line = false, flare = false, sign = false, leftover = false;
            for (UINT x = 80; x < 176; ++x) {
                const auto top = picture[(2 * y + static_cast<UINT>(side)) * kWide + x];
                const auto bottom = picture[(2 * (y + kHigh / 2) + static_cast<UINT>(side)) * kWide + x];
                const double wall = (EyeAt(frame, side) / kPanel + Across(x, kWide)) * (.5 * kWide);
                if (bench::Channel(top, 2) > 85) {
                    const double ray = (EyeAt(frame, side) / kLight + Across(x, kWide)) * (.5 * kWide);
                    lit += std::abs(ray - Bend(y)) < 3 && bench::Channel(top, 2) > 135;
                    line = line || std::abs(ray - Bend(y)) > 6;
                }
                if (bench::Channel(bottom, 2) > 105) {
                    flare = flare || std::abs(wall - 36) < 2;
                    sign = sign || std::abs(wall - PanelAt(frame)) < 1.5;
                    leftover = leftover || (std::abs(wall - PanelAt(frame)) > 4 && std::abs(wall - 36) >= 2);
                }
            }
            absent += lit < 2, duplicate += line, moving += !sign || leftover;
            if (frame == 8) fresh += flare;
            else dark += flare;
        }
    }
    g_panel = g_leanPanel = false;
    std::printf("leaning past light: %u thin, %u copies, %u moving errors, %u new and %u stale\n", absent, duplicate, moving, fresh, dark);
    Check(!moving && fresh == kHigh / 2 - 12 && !dark, "a moving sign keeps its motion, a real one-pixel flash comes and goes");
    Check(!absent && !duplicate, "the inclined and upright parts stay bright with no fine second line on a lean");
