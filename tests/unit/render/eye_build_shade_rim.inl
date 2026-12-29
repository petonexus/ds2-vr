// A sloping bar on the vehicle hides part of a moving shadow in the drawn eye.
// At the edge of the bar, nominal coverage and the sampled visibility need not agree.
// The other eye sees the ground there on both of its last two draws.
// At the last pair a painted edge looks identical to the moving shadow.
// Both have the depth, texture and motion of the ground.
{
    bool visibleOK = true, paintOK = true, shadowOK = true;
    constexpr double plane = 2.5, bar = .25;
    enum class Pattern { Paint, Shade, Reverse, Flash, Colour, Stale };
    for (const int target : {0, 1})
    for (const bool covered : {false, true})
    for (const auto pattern : {Pattern::Paint, Pattern::Shade, Pattern::Reverse, Pattern::Flash, Pattern::Colour, Pattern::Stale}) {
        if (!covered && pattern != Pattern::Paint && pattern != Pattern::Shade) continue;
        const bool shadow = pattern == Pattern::Shade || pattern == Pattern::Reverse;
        const double stride = pattern == Pattern::Reverse ? -.125 : .125;
        const auto when = [&](int frame) { return frame * kStep + (pattern == Pattern::Stale && frame > 3 ? .05 : 0.); };
        // A local patch normal to the view. 6.4 pixels of travel per pair.
        const auto view = [&](int frame, int side) {
            auto eye = Eye(frame, side);
            eye.position[0] = (frame - 6) * stride + (side ? .032 : -.032);
            return eye;
        };
        const double centre = view(6, target).position[0];
        const auto blocked = [&](int side, double u, double v) {
            // At v=0 the bar extends just over three pixels on each side.
            // The projected edge crosses the sweep, without approaching it in the other eye.
            const double offset = view(6, side).position[0] - view(6, 1 - target).position[0];
            const double column = (u + offset / bar - 2 * centre / plane - .115 * v) * kWide / 2;
            return covered && std::abs(column) < 3.25 && std::abs(v) < .38;
        };
        const auto color = [&](int frame, int side, double u, double v) {
            if (blocked(side, u, v)) return kRed;
            const double x = view(frame, side).position[0] + plane * u - centre;
            // An abrupt change, a different hue, or an old picture gives no
            // evidence that an edge is still travelling with the passenger.
            // In these controls the edge stays on the ground after frame five.
            const double edge = pattern == Pattern::Paint ? 0. : stride * ((shadow ? frame : std::min(frame, 5)) - 6);
            const bool dim = pattern == Pattern::Flash && frame <= 3 ? v >= 0 : (x < edge) == (v < 0);
            if (pattern == Pattern::Colour)
                return dim ? bench::Bytes(88, 80, 123, 255) : bench::Bytes(188, 176, 91, 255);
            // The blue pattern moves with the ground, including under the shadow.
            const auto blue = static_cast<unsigned>(std::lround(144 + 48 * std::sin(22 * x)));
            if (pattern == Pattern::Reverse && dim) return bench::Bytes(94, 91, blue * 11 / 20, 255);
            return dim ? bench::Bytes(94, 88, blue / 2, 255) : bench::Bytes(188, 176, blue, 255);
        };
        build->Restart();
        for (int frame = 1; frame <= 6; ++frame) {
            Drawn game;
            game.frame.eyes = {view(frame, 0), view(frame, 1)};
            game.frame.drawn = {frame == 1 || frame % 2 != target, frame == 1 || frame % 2 == target};
            if (frame == 6) Must(!game.frame.drawn[target], "only the opposite eye was drawn at the last pair");
            game.frame.serial = static_cast<std::uint32_t>(200 + frame);
            game.frame.seconds = when(frame);
            std::vector<Pixel> image(2 * kWide * kHigh), depth(2 * kDrawnWide * kDrawnHigh), motion(depth.size());
            const int back = frame == 1 ? 0 : frame == 2 ? 1 : 2;
            for (int side = 0; side < 2; ++side) {
                if (!game.frame.drawn[side]) continue;
                if (back) game.frame.leads[side] = {view(frame - back, side), when(frame) - when(frame - back)};
                const UINT tile = frame == 1 ? static_cast<UINT>(side) : 0;
                for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x)
                    image[(2 * y + tile) * kWide + x] = color(frame, side, Across(x, kWide), Down(y, kHigh));
                for (UINT y = 0; y < kDrawnHigh; ++y) for (UINT x = 0; x < kDrawnWide; ++x) {
                    const bool nearBar = blocked(side, Across(x, kDrawnWide), Down(y, kDrawnHigh));
                    const auto i = (2 * y + tile) * kDrawnWide + x;
                    const float z = static_cast<float>(kNear / (nearBar ? bar : plane));
                    std::memcpy(&depth[i], &z, sizeof z);
                    const double delta = nearBar ? 0. : back * stride / plane;
                    motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(delta / (tile ? -2 : -1)));
                }
            }
            constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
            game.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kWide, image, D3D12_RESOURCE_STATE_COPY_SOURCE);
            game.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWide, depth, common),
                           gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWide, motion, common), kDrawnWide, kDrawnHigh};
            Must(record(game) && !made.given, "alternating eyes on a textured plane");
        }
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        unsigned tested = 0, lost = 0, extra = 0, texture = 0, fringe = 0;
        for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x) {
            const double u = Across(x, kWide), v = Down(y, kHigh);
            const double column = std::abs(u) * kWide / 2;
            if (column < 1.5 || column > 3.5 || std::abs(v) < .08 || std::abs(v) > .28) continue;
            const auto got = picture[(2 * y + static_cast<UINT>(target)) * kWide + x];
            const auto want = color(6, target, u, v);
            const int red = static_cast<int>(bench::Channel(got, 0)) - static_cast<int>(bench::Channel(want, 0));
            const int blue = static_cast<int>(bench::Channel(got, 2)) - static_cast<int>(bench::Channel(want, 2));
            ++tested;
            fringe += bench::Channel(got, 0) > bench::Channel(got, 1) + 60;
            lost += red > 32;
            extra += red < -32;
            texture += std::abs(blue) > 16;
        }
        const char* label = pattern == Pattern::Paint ? "paint" : pattern == Pattern::Shade ? "shadow" :
                            pattern == Pattern::Reverse ? "reverse" : pattern == Pattern::Flash ? "flash" :
                            pattern == Pattern::Colour ? "change of colour" : "stale";
        std::printf("slope %s, %s, %s: %u of %u too light, %u too dark, %u blue errors, %u red rims\n",
                    target ? "right" : "left", covered ? "behind bar" : "in view", label,
                    lost, tested, extra, texture, fringe);
        const bool good = tested >= 300 && (lost + extra) * 100 < tested && texture * 100 < tested;
        if (!covered) visibleOK = visibleOK && good;
        else if (!shadow) paintOK = paintOK && good;
        else shadowOK = shadowOK && good;
    }
    Check(visibleOK, "both eyes see the unobstructed edge and its texture");
    Check(paintOK, "paint, a flash, another hue and stale history keep the ground's colour behind a bar");
    Check(shadowOK, "the moving shadow survives the diagonal edge of the bar, with the road texture beneath");
}
