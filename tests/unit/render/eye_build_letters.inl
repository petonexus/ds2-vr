    // Same letters, first read on the reconstructed pair, then after interpolation and extrapolation.
    {
        constexpr auto format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        constexpr auto dest = D3D12_RESOURCE_STATE_COPY_DEST;
        const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), format, kWide * 2, kHigh, error);
        Must(warp != nullptr, "a generator after eye reconstruction");
        bool negative = true, upright = true, outlined = true, printed = true, lit = true;
        for (const double display : {1.8, 1.24}) {
            g_display = display;
            build->Restart();
            warp->Restart();
            Must(record(Draw(gpu, 1, true, true, 0)), "both views of a display");
            bench::ComPtr<ID3D12Resource> earlier;
            unsigned cold = 0, missingInk = 0, copiesOfInk = 0, violetLost = 0, black = 0;
            unsigned lostLight = 0, staleLight = 0, movedWrong = 0, violet = 0;
            std::array<unsigned, 2> lostWarp{}, copyWarp{}, testedWarp{}, printWarp{};
            for (int frame = 2; frame <= kFlash + 1; ++frame) {
                Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "one eye over the display");
                if (frame < 5) continue;
                const auto direct = gpu.Read(pair.Get(), dest);
                const auto newest = gpu.Picture(format, kWide * 2, direct, dest);
                auto views = made.eyes;
                for (auto& view : views) {
                    view.shown = view.shown_before = kSpans;
                    view.to_before = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
                }
                Must(warp->RecordMotion(gpu.list.Get(), made.motion, views, earlier.Get(), earlier ? newest.Get() : nullptr, error),
                     "the panel and its sign supply the motion");
                gpu.Finish();
                if (frame >= 6 && frame < kFlash) for (unsigned phase = 0; phase < 2; ++phase) {
                    const float fraction = phase ? 1.25f : .5f;
                    Must(warp->RecordPicture(gpu.list.Get(), earlier.Get(), newest.Get(), fraction, error), "generated strokes");
                    gpu.Finish();
                    const auto image = gpu.Read(warp->picture(), dest);
                    for (UINT side = 0; side < 2; ++side) for (UINT y = 10; y < 82; ++y) {
                        bool trueSign = false, wrongSign = false;
                        const double at = PanelAt(frame) + 5. * (fraction - 1);
                        for (UINT x = 48; x < 208; ++x) {
                            const auto ix = (2 * y + side) * kWide + x;
                            const double u = Across(x, kWide), pos = (EyeAt(frame, side) / kLight + u) * (.5 * kWide);
                            const double edge = LetterEdge(pos, y);
                            const unsigned level = bench::Channel(image[ix], 1);
                            testedWarp[phase] += edge < 1;
                            lostWarp[phase] += edge < 1 && level < 130;
                            copyWarp[phase] += edge > 4 && level > 125;
                            const double off = std::abs((EyeAt(frame, side) / display + u) * (.5 * kWide) - at);
                            const unsigned sign = bench::Channel(image[ix + kWide * kHigh], 1);
                            trueSign = trueSign || (off < 1.5 && sign > 145);
                            wrongSign = wrongSign || (off > 4 && off < 13 && sign > 145);
                        }
                        printWarp[phase] += !trueSign || wrongSign;
                    }
                }
                earlier = newest;
                if (frame < 6 || frame == kFlash) continue;
                const UINT side = frame % 2 == 0;
                for (UINT y = 10; y < 82; ++y) {
                    bool newLight = false, rightSign = false, oldSign = false;
                    for (UINT x = 48; x < 208; ++x) {
                        const auto ix = (2 * y + side) * kWide + x;
                        const double u = Across(x, kWide), pos = (EyeAt(frame, side) / kLight + u) * (.5 * kWide);
                        const double wall = (EyeAt(frame, side) / display + u) * (.5 * kWide);
                        const double edge = LetterEdge(pos, y), sign = std::abs(wall - PanelAt(frame));
                        const auto top = direct[ix], bottom = direct[ix + kWide * kHigh];
                        if (frame > kFlash) {
                            black += bench::Channel(top, 1) > 100 || bench::Channel(bottom, 1) > 100;
                            continue;
                        }
                        cold += edge < 1;
                        missingInk += edge < 1 && bench::Channel(top, 1) < 165;
                        copiesOfInk += edge > 4 && bench::Channel(top, 1) > 125;
                        violet += LetterEdge(pos + 6, y) < .7;
                        violetLost += LetterEdge(pos + 6, y) < .7 && bench::Channel(top, 2) < 89;
                        if (bench::Channel(bottom, 1) < 125) continue;
                        newLight = newLight || std::abs(wall - 49) < 2;
                        rightSign = rightSign || sign < 1.5;
                        oldSign = oldSign || (sign > 4 && std::abs(wall - 49) > 3);
                    }
                    if (frame == 8) lostLight += !newLight;
                    else staleLight += newLight;
                    if (frame < kFlash) movedWrong += !rightSign || oldSign;
                }
            }
            std::printf("GLYPH45 %.2f direct %u lost %u extra %u violet %u/%u sign %u flash %u stale %u off %u\n",
                        display, cold, missingInk, copiesOfInk, violetLost, violet, movedWrong, lostLight, staleLight, black);
            for (unsigned phase = 0; phase < 2; ++phase)
                std::printf("GLYPH45 %.2f %s %u lost %u extra %u sign %u\n", display, phase ? "late" : "mid",
                            testedWarp[phase], lostWarp[phase], copyWarp[phase], printWarp[phase]);
            negative &= !movedWrong && !lostLight && !staleLight && !black;
            upright &= cold > 1400 && !missingInk && !copiesOfInk;
            outlined &= violet > 800 && !violetLost;
            for (unsigned phase = 0; phase < 2; ++phase) {
                printed &= !printWarp[phase];
                lit &= testedWarp[phase] > 2800 && !lostWarp[phase] && !copyWarp[phase];
            }
        }
        g_display = 0;
        Check(negative, "a real sign travels and a flash appears and vanishes");
        Check(upright, "bright letters over the near and far parts of a display");
        Check(outlined, "the second colour remains visible");
        Check(printed, "the printed sign travels in generated pictures");
        Check(lit, "generated letters keep one bright stroke");
    }
    // Display motion belongs to neither of the two suspended strokes.
    bool violetKept = true, litKept = true, plateKept = true;
    for (bool brightEdge : {false,true}) for (double step : {-.005, .005}) {
        g_highCrossing = brightEdge;
        g_display = 1.28;
        g_lean = step;
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "both eyes before the crossing");
        unsigned samples = 0, echoes = 0, lostViolet = 0, centres = 0, lostCyan = 0;
        unsigned sign = 0, flash = 0, stale = 0, off = 0;
        for (int frame = 2; frame <= kFlash + 1; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "lean past two colours");
            if (frame < 6 || frame == kFlash) continue;
            const auto direct = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            const int side = frame % 2 == 0 ? 1 : 0;
            for (UINT y = 10; y < 82; ++y) {
                bool movingStroke = false, other = false, flare = false;
                for (UINT x = 64; x < 192; ++x) {
                    const auto i = (2 * y + static_cast<UINT>(side)) * kWide + x;
                    const auto top = direct[i], bottom = direct[i + kWide * kHigh];
                    const auto green = bench::Channel(top, 1), blue = bench::Channel(top, 2);
                    const bool bright = bench::Channel(bottom, 1) > 145;
                    if (frame > kFlash) {
                        off += green > 100 || blue > 90 || bright;
                        continue;
                    }
                    const double wall = (EyeAt(frame, side) / g_display + Across(x, kWide)) * (.5 * kWide);
                    const double own = StrokePosition(wall, frame, side, y), drawn = StrokePosition(wall, frame, 1 - side, y);
                    // Score the intersection of the current and prior violet cores. Empty black fails too.
                    if (std::abs(drawn) < .5) {
                        ++samples;
                        echoes += green > 145;
                        lostViolet += green < 58 || green > 112 || blue <= green + 20;
                    }
                    if (std::abs(own) < .5) {
                        ++centres;
                        lostCyan += green < 175;
                    }
                    const double d = std::abs(wall - PanelAt(frame));
                    movingStroke = movingStroke || (bright && d < 1.5);
                    flare = flare || (bright && std::abs(wall - 42) < 2);
                    other = other || (bright && d > 4 && std::abs(wall - 42) > 4);
                }
                if (frame > kFlash) continue;
                sign += !movingStroke || other;
                if (frame == 8) flash += !flare;
                else stale += flare;
            }
        }
        std::printf("%s crossed strokes %+.3f: violet %u lost %u copies %u cyan %u lost %u moving %u flash %u stale %u off %u\n",
                    brightEdge ? "bright" : "dark", step, samples, lostViolet, echoes, centres, lostCyan, sign, flash, stale, off);
        plateKept &= !sign && !flash && !stale && !off;
        violetKept &= samples >= 250 && !echoes && !lostViolet;
        litKept &= centres >= 250 && !lostCyan;
        g_lean = g_display = 0;
    }
    g_highCrossing = false;
    Check(plateKept, "printed light, colour, flash and extinction keep their time");
    Check(violetKept, "a real violet outline survives the shifted cyan in the other view");
    Check(litKept, "the emitted stroke remains on its own ray");
    // The luminous stem and the print behind it both get the motion of the plate.
    bool outlineOK = true, onTime = true, singleStroke = true, plateOK = true;
    for (bool band : {true, false}) for (double display : {1.28, 1.8}) for (double step : {0., .0015, -.0015}) {
        g_display = display;
        g_lean = step;
        g_pulsing = true;
        g_lightBand = band;
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "two views of a pulsing stem");
        unsigned patchSamples = 0, misses = 0;
        unsigned pulseRows = 0, echoRows = 0, thinRows = 0, missingViolet = 0, crestLost = 0;
        unsigned wrongMotion = 0, wrongHue = 0, wrongFlash = 0, litAfter = 0;
        for (int frame = 2; frame <= kFlash + 1; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "one eye of the pulsing stem");
            if (frame < 6 || frame == kFlash) continue;
            const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            const int side = frame % 2 == 0 ? 1 : 0;
            for (UINT y = 12; y < 82; ++y) {
                unsigned brightCore = 0;
                bool violetCore = false, echo = false, whiteCore = false;
                bool movingCore = false, wrongPrint = false, changedHue = false, flashCore = false;
                for (UINT x = 64; x < 192; ++x) {
                    const auto i = (2 * y + static_cast<UINT>(side)) * kWide + x;
                    const auto top = image[i], bottom = image[i + kWide * kHigh];
                    const auto red = bench::Channel(top, 0), green = bench::Channel(top, 1), blue = bench::Channel(top, 2);
                    const auto r = bench::Channel(bottom, 0), g = bench::Channel(bottom, 1), b = bench::Channel(bottom, 2);
                    if (frame > kFlash) {
                        litAfter += green > 100 || blue > 95 || g > 100 || r > 100;
                        continue;
                    }
                    const double u = Across(x, kWide);
                    const double ray = (EyeAt(frame, side) / kLight + u) * (.5 * kWide);
                    const double wall = (EyeAt(frame, side) / display + u) * (.5 * kWide);
                    if (std::abs(ray) < 1.5 && green > 175 && blue > 180) {
                        ++brightCore;
                        whiteCore = whiteCore || red > 180;
                    }
                    if (std::abs(ray + 6.) < 1.5 && blue > green + 20 && blue > 90) violetCore = true;
                    echo = echo || (std::abs(ray) > 5 && green > 145 && blue > 145);
                    if (frame == 6 && std::abs(wall + 55.) < 1.) {
                        ++patchSamples;
                        misses += r < 120 || r > 144 || g < 145 || g > 169 || b < 145 || b > 169;
                    }
                    if (std::abs(wall + 42.) < 1.5)
                        changedHue = changedHue || (frame < 7 ? b > 173 && r < 150 : r > 185 && b < 100);
                    if (std::abs(wall - 42.) < 2.5 && g > 165 && r > 155) flashCore = true;
                    if (std::abs(wall - PanelAt(frame)) < 1.5 && g > 165) movingCore = true;
                    if (std::abs(wall) < 30 && std::abs(wall - PanelAt(frame)) > 4 && g > 145) wrongPrint = true;
                }
                if (frame > kFlash) continue;
                ++pulseRows;
                echoRows += echo;
                thinRows += brightCore < 2;
                missingViolet += !violetCore;
                // Once both eyes have seen the peak, and again after both have seen the decay.
                crestLost += (frame == 7 && !whiteCore) || (frame == 9 && whiteCore);
                wrongMotion += !movingCore || wrongPrint;
                wrongHue += !changedHue;
                wrongFlash += flashCore != (frame == 7);
            }
        }
        std::printf("%s %.2f %+.4f rows %u echo %u thin %u tint %u peak %u print %u hue %u flash %u off %u\n",
                    band ? "band" : "pulse", display, step, pulseRows, echoRows, thinRows, missingViolet, crestLost, wrongMotion, wrongHue, wrongFlash, litAfter);
        std::printf("subdued print %s %.2f %+.4f samples %u missed %u\n", band ? "band" : "pulse",
                    display, step, patchSamples, misses);
        plateOK &= patchSamples >= 70 && !misses;
        outlineOK &= pulseRows == 280 && !thinRows && !missingViolet && !crestLost;
        onTime &= !wrongMotion && !wrongHue && !wrongFlash && !litAfter;
        singleStroke &= !echoRows;
        g_pulsing = false;
        g_lightBand = false;
        g_display = g_lean = 0;
    }
    Check(plateOK, "a genuine dim colour change without a bright texel follows the plate immediately");
    Check(outlineOK, "one bright stroke retains its outline, pulse and decay");
    Check(onTime, "a true colour change, flash, moving print and extinction keep their timing");
    Check(singleStroke, "the brightening stroke does not project another one at the depth of the plate");
    // A repeating print is especially hard to distinguish from suspended light.
    // Score only the centres of bars and gaps. A frozen or inverted pattern fails.
    bool printMoves = true;
    g_bars = true;
    for (double display : {1.28, 1.8}) for (double step : {0., .0015, -.0015}) {
        g_display = display;
        g_lean = step;
        build->Restart();
        Must(record(Draw(gpu, 1, true, true, 0)), "both eyes on the conveyor");
        std::array<unsigned, 3> bars{}, gaps{}, erased{}, filled{};
        for (int frame = 2; frame <= 9; ++frame) {
            Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)),
                 "one eye of the repeating print");
            if (frame < 6) continue;
            const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            const int side = frame % 2 == 0 ? 1 : 0;
            for (UINT y = 4; y < kHigh - 4; ++y) {
                const UINT band = y / (kHigh / 3);
                if (y % (kHigh / 3) < 4 || y % (kHigh / 3) >= kHigh / 3 - 4) continue;
                for (UINT x = 64; x < 192; ++x) {
                    const double wall = (EyeAt(frame, side) / display + Across(x, kWide)) * (.5 * kWide);
                    const double offset = BarOffset(wall, frame, y);
                    const auto i = (2 * y + static_cast<UINT>(side)) * kWide + x;
                    if (offset < .75) {
                        ++bars[band];
                        erased[band] += bench::Channel(image[i], 1) < 200;
                    }
                    if (offset > 4.25) {
                        ++gaps[band];
                        filled[band] += bench::Channel(image[i], 1) > 135;
                    }
                }
            }
        }
        for (UINT band = 0; band < 3; ++band) {
            std::printf("repeat print %.2f %+.4f %s bars %u lost %u gaps %u filled %u\n", display, step,
                        band == 0 ? "violet" : band == 1 ? "dark" : "grey", bars[band], erased[band], gaps[band], filled[band]);
            printMoves &= bars[band] > 3500 && gaps[band] > 3500 && !erased[band] && !filled[band];
        }
    }
    g_bars = false;
    g_display = g_lean = 0;
    // A coloured outline brighter than the usual dark wall. Count both
    // displaced highlights and erasures. The sign itself must pulse on time.
    {
        g_brightOutline = true;
        bool outlineKept = true, centresKept = true, printOnTime = true;
        for (double display : {1.28, 1.8}) {
            g_display = display;
            build->Restart();
            Must(record(Draw(gpu, 1, true, true, 0)), "both views of a luminous outline");
            unsigned outlineSamples = 0, outlineCopies = 0, wrongTint = 0, litSamples = 0, lostCentre = 0;
            unsigned lateSign = 0, flashErrors = 0, wrongPrint = 0, wrongHue = 0, afterglow = 0;
            for (int frame = 2; frame <= kFlash + 1; ++frame) {
                Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)),
                     "one eye across the outline");
                if (frame < 6 || frame == kFlash) continue;
                const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
                const int side = frame % 2 == 0 ? 1 : 0;
                for (UINT y = 12; y < 82; ++y) {
                    bool grey = false, flash = false, printSeen = false, wrong = false, white = false;
                    for (UINT x = 64; x < 192; ++x) {
                        const auto i = (2 * y + static_cast<UINT>(side)) * kWide + x;
                        const auto top = image[i], bottom = image[i + kWide * kHigh];
                        const auto r = bench::Channel(top, 0), g = bench::Channel(top, 1), b = bench::Channel(top, 2);
                        const auto red = bench::Channel(bottom, 0), green = bench::Channel(bottom, 1);
                        if (frame > kFlash) {
                            afterglow += g > 95 || b > 95 || green > 95 || red > 95;
                            continue;
                        }
                        const double wall = (EyeAt(frame, side) / display + Across(x, kWide)) * (.5 * kWide);
                        if (std::abs(ColumnPosition(wall, 1 - side, y)) < 1.) {
                            ++outlineSamples;
                            outlineCopies += g >= 165 && b >= 165;
                            wrongTint += r < 64 || r > 96 || g < 85 || g > 116 || b <= g + 20 || b < 120 || b > 155;
                        }
                        if (std::abs(ColumnPosition(wall, side, y)) < 1.) {
                            ++litSamples;
                            lostCentre += g < 185 || b < 185 || (frame == 7 && r < 185) || (frame == 9 && r > 160);
                        }
                        const bool lit = green > 190 && red > 170;
                        grey = grey || (std::abs(wall + 43.) < 1.5 && lit);
                        flash = flash || (std::abs(wall - 43.) < 1.5 && lit);
                        white = white || (std::abs(wall + 28.) < 1.5 && lit);
                        const double gap = std::abs(wall - PanelAt(frame));
                        printSeen = printSeen || (gap < 1.5 && lit);
                        wrong = wrong || (gap > 4 && std::abs(wall) < 20 && lit);
                    }
                    if (frame > kFlash) continue;
                    lateSign += !grey;
                    flashErrors += flash != (frame == 7);
                    wrongPrint += !printSeen || wrong;
                    wrongHue += !white;
                }
            }
            std::printf("bright outline %.2f samples %u echo %u tint %u core %u lost %u grey %u flash %u sign %u hue %u off %u\n",
                        display, outlineSamples, outlineCopies, wrongTint, litSamples, lostCentre,
                        lateSign, flashErrors, wrongPrint, wrongHue, afterglow);
            outlineKept &= outlineSamples > 500 && !outlineCopies && !wrongTint;
            centresKept &= litSamples > 500 && !lostCentre;
            printOnTime &= !lateSign && !flashErrors && !wrongPrint && !wrongHue && !afterglow;
        }
        g_brightOutline = false;
        g_display = 0;
        Check(printOnTime, "a real sign over grey, a flash over colour, moving print and a hue change keep their timing");
        Check(centresKept, "the crossing light keeps its centre, pulse and decay");
        Check(outlineKept, "the brighter secondary stroke keeps its own colour without a second white stroke");
    }
    Check(printMoves, "the repeating print follows the moving surface in both eyes");
    // A native-pixel crop of a full view. Besides checking the centres,
    // count the part of each interior that cannot be recovered by sampling
    // the previous eye at the disparity of the wall, even after a match.
    {
        bool windowsIntact = true, wallTimely = true, inView = true;
        const auto wider = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 6, kHigh, error);
        Must(wider != nullptr, "room for the full crossing");
        wider->PreferOwn(true);
        const auto field = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 6, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        render::EyeBuild::Made fieldMade;
        for (auto crop : {TurnWindow::Quarter, TurnWindow::Letters, TurnWindow::Bars}) {
            g_turnWindow = crop;
            const auto lens = WideLens();
            const UINT pixels = kWide * TurnColumns(), margin = (pixels - kWide) / 2;
            const auto recordWindow = [&](const Drawn& input) {
                if (!margin) return record(input);
                const bool done = wider->Record(gpu.list.Get(), input.picture.Get(), input.motion, input.frame, field.Get(), fieldMade, error);
                gpu.Finish();
                return done;
            };
            g_display = lens.wall;
            for (int direction : {-1, 1}) for (int jump : {6, 7}) {
                g_turnSign = direction;
                g_turnFrame = jump;
                if (margin) wider->Restart(); else build->Restart();
                Must(recordWindow(Draw(gpu, 1, true, true, 0)), "both eyes before a full scale turn");
                for (int frame = 2; frame <= jump; ++frame)
                    Must(recordWindow(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "turn at full scale");
                const auto image = gpu.Read(margin ? field.Get() : pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
                const int side = jump % 2 == 0 ? 1 : 0;
                const auto target = WindowEye(jump, side), peer = WindowEye(jump, 1 - side);
                if (crop == TurnWindow::Bars) {
                    // The whole print is flat and stationary. A small drift before
                    // the step can make different bars look like one suspended stroke.
                    unsigned gaps = 0, filled = 0, stripes = 0, erased = 0;
                    for (UINT x = margin; x < margin + kWide; ++x) {
                        const auto at = TurnSurface(target, Across(x, pixels), 0);
                        const double distance = std::abs(std::remainder(at.x / kTurnPitch, 1.));
                        if (distance >= .05 && distance <= .45) continue;
                        for (UINT y = 6; y < kHigh - 6; ++y) {
                            const auto pixel = image[(2 * y + static_cast<UINT>(side)) * pixels + x];
                            const auto green = bench::Channel(pixel, 1), blue = bench::Channel(pixel, 2);
                            if (distance < .05) {
                                ++gaps;
                                filled += green < 70 || green >= 130 || blue < green + 20;
                            } else {
                                ++stripes;
                                erased += green < 185 || blue < 185;
                            }
                        }
                    }
                    std::printf("turn static bars %+d eye %d gaps %u filled %u bars %u erased %u\n",
                                direction, side, gaps, filled, stripes, erased);
                    Check(gaps > 1000 && stripes > 1000 && !filled && !erased, "a static print keeps its own colours as the head accelerates");
                    continue;
                }
                const auto prior = WindowEye(jump - 1, side);
                const auto otherPrior = WindowEye(jump - 1, 1 - side);
                unsigned raysOutside = 0, previouslyOutside = 0;
                double required = 0;
                unsigned centres = 0, lostCentres = 0, flanks = 0, lostFlanks = 0;
                unsigned wrongRay = 0, lostRay = 0, edits = 0, delayedEdits = 0;
                for (UINT y = 6; y < kHigh - 6; ++y) {
                    if (y % 48 < 6 || y % 48 >= 42) continue;
                    for (UINT x = 6; x < kWide - 6; ++x) {
                        const auto at = TurnSurface(target, Across(x + margin, pixels), Down(y, kHigh));
                        const auto pixel = image[(2 * y + static_cast<UINT>(side)) * pixels + x + margin];
                        const auto green = bench::Channel(pixel, 1), blue = bench::Channel(pixel, 2);
                        const bool tint = green >= 70 && green < 130 && blue >= green + 20;
                        if (y >= kHigh / 2) {
                            const double wall = at.x * lens.fx / lens.wall - lens.cx + .16 * y;
                            if (std::abs(std::abs(wall) - 27) >= .2) continue;
                            ++edits;
                            delayedEdits += wall < 0 ? green < 185 : !tint;
                            continue;
                        }
                        const double a = std::abs(WindowRay(target, at, lens)), b = std::abs(WindowRay(peer, at, lens));
                        const double oldRay = std::abs(WindowRay(prior, at, lens)), width = WindowRadius(y);
                        const bool centre = a < width - 1.25 && std::abs(b - lens.gap) < width - 1.25;
                        const bool flank = b < width - 1.25 && std::abs(a - lens.gap) < width - 1.25;
                        if (!centre && !flank) continue;
                        const double half = RequiredMargin(lens, at, target, peer, prior, otherPrior);
                        required = std::max(required, half);
                        raysOutside += half > .5 * pixels;
                        previouslyOutside += half > .5 * kWide;
                        centres += centre;
                        flanks += flank;
                        const bool erased = centre ? green < 185 || blue < 185 : !tint;
                        lostCentres += centre && erased;
                        lostFlanks += flank && erased;
                        if ((centre ? oldRay : std::abs(oldRay - lens.gap)) > width + .75) {
                            ++wrongRay;
                            lostRay += erased;
                        }
                    }
                }
                std::printf("turn crop %s %+d eye %d core %u lost %u violet %u lost %u wrong ray %u lost %u edits %u late %u\n",
                            crop == TurnWindow::Quarter ? "quarter" : "letters", direction, side,
                            centres, lostCentres, flanks, lostFlanks, wrongRay, lostRay, edits, delayedEdits);
                std::printf("witness width %u required half %.2f outside %u previously outside %u\n",
                            pixels, required, raysOutside, previouslyOutside);
                inView &= !raysOutside;
                windowsIntact &= centres > 80 && flanks > 80 && !lostCentres && !lostFlanks && !lostRay;
                if (crop == TurnWindow::Quarter) windowsIntact &= wrongRay > 100;
                wallTimely &= edits >= 36 && !delayedEdits;
            }
        }
        g_turnWindow = TurnWindow::Small;
        g_turnSign = g_turnFrame = 0;
        g_display = 0;
        Check(inView, "all scored crossings and their stereo witnesses are in the supplied images");
        Check(wallTimely, "a change on the wall is current at native resolution");
        Check(windowsIntact, "the projected foreground reaches its own ray at native resolution");
        TurnMaps(gpu, *wider, field.Get());
    }
    // A single bright stroke on a dark wall must still lose its displaced copy.
    // This case has no second colour with which to prove a crossing.
    {
        g_turnWindow = TurnWindow::Lone;
        const auto lens = WideLens();
        g_display = lens.wall;
        bool noEcho = true, switched = true;
        for (int direction : {-1, 1}) for (int jump : {6, 7}) {
            g_turnSign = direction;
            g_turnFrame = jump;
            build->Restart();
            Must(record(Draw(gpu, 1, true, true, 0)), "a lone stroke before turning");
            for (int frame = 2; frame <= jump; ++frame)
                Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "turn past a lone stroke");
            const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            const int side = jump % 2 == 0 ? 1 : 0;
            const auto target = WindowEye(jump, side), peer = WindowEye(jump, 1 - side);
            const auto prior = WindowEye(jump - 1, side), otherPrior = WindowEye(jump - 2, 1 - side);
            unsigned samples = 0, echo = 0, hidden = 0, flips = 0, stale = 0;
            for (UINT y = 6; y < kHigh - 6; ++y) {
                if (y % 48 < 6 || y % 48 >= 42) continue;
                for (UINT x = 6; x < kWide - 6; ++x) {
                    const auto at = TurnSurface(target, Across(x, kWide), Down(y, kHigh));
                    const auto green = bench::Channel(image[(2 * y + static_cast<UINT>(side)) * kWide + x], 1);
                    if (y >= kHigh / 2) {
                        const double wall = at.x * lens.fx / lens.wall - lens.cx + .16 * y;
                        if (std::abs(std::abs(wall) - 27) >= .2) continue;
                        ++flips;
                        stale += wall < 0 ? green < 185 : green >= 70;
                    } else if (std::abs(WindowRay(peer, at, lens)) < .35 && std::abs(WindowRay(target, at, lens)) > 6 &&
                               std::abs(WindowRay(otherPrior, at, lens)) > 2.5) {
                        ++samples;
                        hidden += RequiredMargin(lens, at, target, peer, prior, otherPrior) > .5 * kWide;
                        echo += green >= 70;
                    }
                }
            }
            std::printf("lone turn %+d eye %d samples %u copies %u hidden %u edits %u late %u\n",
                        direction, side, samples, echo, hidden, flips, stale);
            noEcho &= samples >= 30 && !echo && !hidden;
            switched &= flips >= 36 && !stale;
        }
        g_turnWindow = TurnWindow::Small;
        g_turnSign = g_turnFrame = 0;
        g_display = 0;
        Check(switched, "a bright stroke switched on or off on a dark wall follows the current draw");
        Check(noEcho, "a lone fixed stroke keeps no second copy on the dark wall in either eye on a first turn");
    }
    // On the first turn the drawn eye has moved between its exposures,
    // while the two older pictures of the other eye still share a pose.
    {
        bool firstTurn = true, signTimely = true;
        g_display = 1.28;
        for (int direction : {-1, 1}) for (int jump : {6, 7}) {
            g_turnSign = direction;
            g_turnFrame = jump;
            build->Restart();
            Must(record(Draw(gpu, 1, true, true, 0)), "start at rest before turning");
            for (int frame = 2; frame <= jump; ++frame)
                Must(record(Draw(gpu, frame, frame % 2 == 0, frame % 2 == 1, frame == 2 ? 1 : 2)), "first turn");
            const auto image = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            const int side = jump % 2 == 0 ? 1 : 0;
            const auto ownEye = TurnEye(jump, side), drawnEye = TurnEye(jump, 1 - side);
            unsigned rimCount = 0, rimLost = 0, coreCount = 0, coreLost = 0;
            std::array<unsigned, 2> changes{}, delayed{};
            for (UINT y = 6; y < kHigh - 6; ++y) {
                if (y % 48 < 6 || y % 48 >= 42) continue;
                for (UINT x = 68; x < 188; ++x) {
                    const auto at = TurnSurface(ownEye, Across(x, kWide), Down(y, kHigh));
                    const auto pixel = image[(2 * y + static_cast<UINT>(side)) * kWide + x];
                    const auto green = bench::Channel(pixel, 1), blue = bench::Channel(pixel, 2);
                    const bool colour = green >= 70 && green < 130 && blue >= green + 20;
                    if (y < kHigh / 2) {
                        const double ownRay = std::abs(TurnStroke(ownEye, at)), projected = std::abs(TurnStroke(drawnEye, at));
                        if (y < 48 && projected < .45 && std::abs(ownRay - 19.2) < .8) {
                            ++rimCount;
                            rimLost += !colour;
                        }
                        if (y >= 48 && std::abs(projected - 19.2) < .45 && ownRay < .8) {
                            ++coreCount;
                            coreLost += green < 185 || blue < 185;
                        }
                        continue;
                    }
                    const double wall = at.x * 128 / g_display + .16 * y;
                    if (std::abs(std::abs(wall) - 27) >= .2) continue;
                    const UINT band = y < 144 ? 0 : 1;
                    ++changes[band];
                    delayed[band] += wall < 0 ? green < 185 : !colour;
                }
            }
            std::printf("first turn %+d eye %d violet %u lost %u core %u lost %u change %u late %u slit %u late %u\n",
                        direction, side, rimCount, rimLost, coreCount, coreLost, changes[0], delayed[0], changes[1], delayed[1]);
            firstTurn &= rimCount >= 20 && coreCount >= 20 && !rimLost && !coreLost;
            for (UINT i = 0; i < 2; ++i) signTimely &= changes[i] >= 18 && !delayed[i];
        }
        g_turnSign = g_turnFrame = 0;
        g_display = 0;
        Check(signTimely, "the changed print and the narrow slit follow the current picture on the first turn");
        Check(firstTurn, "each eye keeps the bright stroke and violet outline on the first turn");
    }
