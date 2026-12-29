// A point on the ground can alternate between dark and light on four consecutive
// draws because a gap in the shadow moves with the camera. Both eyes see it.
// The same history at one point also occurs with real fixed, eye-specific lights.
{
    enum class Marks { Gap, Backwards, Fixed, Offset, Painted, Hue };
    bool moveOK = true, lightOK = true;
    for (const int target : {0, 1})
    for (const auto marks : {Marks::Gap, Marks::Backwards, Marks::Fixed, Marks::Offset, Marks::Painted, Marks::Hue}) {
        const bool moving = marks == Marks::Gap || marks == Marks::Backwards;
        constexpr double plane = 2.5;
        const double stride = marks == Marks::Backwards ? -.125 : .125;  // 6.4 pixels per pair
        const auto view = [&](int frame, int side) {
            auto eye = Eye(frame, side);
            eye.position[0] = (frame - 6) * stride + (side ? .032 : -.032);
            return eye;
        };
        const double centre = view(6, target).position[0];
        const auto color = [&](int frame, int side, double u) {
            const double x = (view(frame, side).position[0] - centre + u * plane) / stride;
            // At x=0 the gap was here one frame ago and full sun three frames ago.
            const double place = moving ? x - (frame - 6) : x;
            const bool gap = std::abs(place - 1) < .5 || place > 2.5;
            // In the harder fixed control the drawn eye sees light one stride
            // over. Two reciprocal samples alone would erase a real light.
            const bool fixed = side == target ? std::abs(x) < .5 : marks == Marks::Offset && std::abs(x - 1) < .5;
            const bool lit = moving || marks == Marks::Painted ? gap : fixed;
            const auto grain = static_cast<unsigned>(std::lround(3 + 3 * std::sin(2.1 * x)));
            if (!lit) return bench::Bytes(90, 85, 76 + grain, 255);
            if (marks == Marks::Hue) return bench::Bytes(75, 191, 235, 255);
            return bench::Bytes(220, 191, 151 + grain, 255);
        };
        build->Restart();
        for (int frame = 1; frame <= 6; ++frame) {
            Drawn game;
            game.frame.eyes = {view(frame, 0), view(frame, 1)};
            game.frame.drawn = {frame == 1 || frame % 2 != target, frame == 1 || frame % 2 == target};
            game.frame.serial = static_cast<std::uint32_t>(300 + frame);
            game.frame.seconds = frame * kStep;
            std::vector<Pixel> image(2 * kWide * kHigh), depth(2 * kDrawnWide * kDrawnHigh), motion(depth.size());
            const int back = frame == 1 ? 0 : frame == 2 ? 1 : 2;
            for (int side = 0; side < 2; ++side) {
                if (!game.frame.drawn[side]) continue;
                if (back) game.frame.leads[side] = {view(frame - back, side), back * kStep};
                const UINT tile = frame == 1 ? static_cast<UINT>(side) : 0;
                for (UINT y = 0; y < kHigh; ++y) for (UINT x = 0; x < kWide; ++x)
                    image[(2 * y + tile) * kWide + x] = color(frame, side, Across(x, kWide));
                for (UINT y = 0; y < kDrawnHigh; ++y) for (UINT x = 0; x < kDrawnWide; ++x) {
                    const auto i = (2 * y + tile) * kDrawnWide + x;
                    const float z = static_cast<float>(kNear / plane);
                    std::memcpy(&depth[i], &z, sizeof z);
                    const double delta = back * stride / plane;
                    motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(delta / (tile ? -2 : -1)));
                }
            }
            constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
            game.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kWide, image, D3D12_RESOURCE_STATE_COPY_SOURCE);
            game.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kDrawnWide, depth, common),
                           gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawnWide, motion, common), kDrawnWide, kDrawnHigh};
            Must(record(game) && !made.given, "alternating draws over visible ground");
        }
        const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        unsigned tested = 0, wrong = 0;
        for (UINT y = 48; y < kHigh - 48; ++y) for (UINT x = kWide / 2 - 2; x < kWide / 2 + 2; ++x) {
            const auto got = picture[(2 * y + static_cast<UINT>(target)) * kWide + x];
            const auto want = color(6, target, Across(x, kWide));
            int worstChannel = 0;
            for (unsigned n = 0; n < 3; ++n)
                worstChannel = std::max(worstChannel, std::abs(static_cast<int>(bench::Channel(got, n)) - static_cast<int>(bench::Channel(want, n))));
            ++tested;
            wrong += worstChannel > 12;
        }
        const char* label = marks == Marks::Gap ? "moving gap" : marks == Marks::Backwards ? "reverse gap" :
                            marks == Marks::Fixed ? "fixed" : marks == Marks::Offset ? "offset light" :
                            marks == Marks::Painted ? "paint" : "cyan";
        std::printf("ground gap %s, %s: %u of %u wrong\n", target ? "right" : "left", label, wrong, tested);
        (moving ? moveOK : lightOK) &= tested >= 300 && wrong == 0;
    }
    Check(lightOK, "fixed lights, an offset light and paint survive the camera step");
    Check(moveOK, "a moving gap does not leave last frame's light inside this frame's shadow");
}
