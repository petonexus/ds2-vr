std::vector<float> ReadFine(bench::Gpu& gpu, ID3D12Resource* texture) {
    UINT64 total = 0;
    const auto layout = Layout(gpu, texture, total);
    const auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    to.PlacedFootprint = layout;
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Finish();
    void* bytes = nullptr;
    Must(SUCCEEDED(readback->Map(0, nullptr, &bytes)), "the detail is read");
    std::vector<float> out(std::size_t{kFineWide} * kFineHigh);
    for (UINT y = 0; y < kFineHigh; ++y)
        for (UINT x = 0; x < kFineWide; ++x)
            out[y * kFineWide + x] = static_cast<float>(static_cast<const std::int8_t*>(bytes)[layout.Offset + y * layout.Footprint.RowPitch + x]) / 127 * render::kMostStops;
    readback->Unmap(0, nullptr);
    return out;
}

// A fine pattern on a wall, far from the strand. Half a sample separates the two eyes after whole samples are taken out,
// but only .038 of one separates an eye from its previous picture. The base pictures agree to a few shades.
void WallDetail(bench::Gpu& gpu, render::EyeBuild& build, ID3D12Resource* pair) {
    const Parts parts{"wall", {{{0, 0, 1, 1}, {0, 0, 1, 1}}}};
    g_scene = Scene::Strand;
    enum class Map { Absent, Expired, Fresh, Panel };
    for (const auto map : {Map::Absent, Map::Expired, Map::Fresh, Map::Panel}) {
        g_panel = map == Map::Panel;
        const bool with_last = map != Map::Absent;
        build.Restart();
        std::array<render::PairMiddle, 2> last;
        render::EyeBuild::Made made;
        std::string error;
        double square = 0;
        unsigned samples = 0;
        for (int frame = 1; frame <= 7; ++frame) {
            const int drawn = frame % 2, other = 1 - drawn;
            auto game = Draw(gpu, frame, frame == 1 || !drawn, drawn == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2);
            // The same view difference after two frame periods. A previous map still exists and matches its serial.
            if (map == Map::Expired) {
                game.frame.seconds *= 2;
                for (auto& lead : game.frame.leads) if (lead) lead->seconds *= 2;
            }
            game.frame.parts = parts.place;
            render::PairMiddle now;
            now.width = kFineWide, now.height = kFineHigh;
            for (int side = 0; side < 2; ++side)
                if (game.frame.drawn[side]) now.stops[side] = FineOf(gpu, parts, frame, side), now.has[side] = true, now.place[side] = parts.place[side];
            const auto lent = Room(gpu);
            const render::EyeBuild::Lending lending{&now, with_last ? &last[other] : nullptr, game.frame.serial - 1, lent.Get()};
            Must(build.Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair, made, error, &lending), "the wall is recorded");
            gpu.Finish();
            last[drawn] = now;
            if (frame < 4) continue;
            Must(made.lent, "the wall has a detail map");
            const auto is = ReadFine(gpu, lent.Get());
            if (g_panel) {
                // The finer picture reports positive detail only on the suspended light. A strand
                // borrowed from the drawn eye or moved along with the panel gives a negative value.
                for (UINT x = 0; x < kFineWide; ++x) {
                    const UINT y = kFineHigh / 4;
                    const auto at = parts.At(other, x, y);
                    if (std::abs((EyeAt(frame, other) / kLight + at[0]) * (.5 * kWide)) > .75) continue;
                    const double delta = is[y * kFineWide + x] - .35;
                    square += delta * delta;
                    ++samples;
                }
                continue;
            }
            for (UINT y = 16; y < kFineHigh - 16; ++y)
                for (UINT x = kFineWide / 8; x < kFineWide * 3 / 8; ++x) {
                    const auto at = parts.At(other, x, y);
                    const double delta = is[y * kFineWide + x] - Fine(Seen(frame, other, at[0], at[1]));
                    square += delta * delta;
                    ++samples;
                }
        }
        if (g_panel) {
            g_panel = false;
            Check(samples >= 8 && square < samples * .025 * .025, "the light's own fine detail stays on it as the panel moves behind it");
            continue;
        }
        const double rms = std::sqrt(square / samples);
        const char* age = !with_last ? "absent" : map == Map::Expired ? "67 ms old" : "33 ms old";
        std::printf("fine wall, previous map %s: %.5f stops RMS error against a drawn eye\n", age, rms);
        if (map == Map::Fresh) Check(rms < render::kMostStops / 127, "the steady wall keeps its detail to one step of the map");
        else Check(rms > .02 && rms < .08, "without a recent map the wall still borrows fine detail from the other eye");
    }
}

// The made eye takes the detail of the drawn one along to where each thing is in it, and that of its own last picture where the other has none.
void TheDetailIsLent(bench::Gpu& gpu, const Parts& parts, bool with_last) {
    std::printf("%s, %s\n", parts.name, with_last ? "with its own last picture" : "from the other eye alone");
    std::string error;
    g_scene = Scene::Square;
    const auto build = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, error);
    const auto pair = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    render::EyeBuild::Made made;
    std::array<render::PairMiddle, 2> last;  // of each eye, from its last picture
    std::array<std::uint32_t, 2> serial{};
    for (int frame = 1; frame < 7; ++frame) {
        const bool both = frame == 1;
        const int drawn = frame % 2, other = 1 - drawn;
        auto game = Draw(gpu, frame, both || drawn == 0, both || drawn == 1, both ? 0 : frame == 2 ? 1 : 2);
        game.frame.parts = parts.place;
        render::PairMiddle now;
        now.width = kFineWide, now.height = kFineHigh;
        for (int side = 0; side < 2; ++side)
            if (game.frame.drawn[side]) now.stops[side] = FineOf(gpu, parts, frame, side), now.has[side] = true, now.place[side] = parts.place[side];
        const auto lent = Room(gpu);
        const render::EyeBuild::Lending lending{&now, with_last ? &last[other] : nullptr, serial[other], lent.Get()};
        Must(build->Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair.Get(), made, error, &lending), "a frame is recorded");
        gpu.Finish();
        Check(made.lent == !both, "an eye that was drawn takes nothing from anybody");
        for (int side = 0; side < 2; ++side) if (game.frame.drawn[side]) last[side] = now, serial[side] = game.frame.serial;
        if (both) continue;

        const auto is = ReadFine(gpu, lent.Get());
        unsigned all = 0, whole = 0, wrong = 0, edge = 0, strip = 0, bare = 0;
        float rim = 9;
        for (UINT y = 0; y < kFineHigh; ++y) {
            for (UINT x = 1; x < kFineWide; ++x) {
                const auto at = parts.At(other, x, y);
                const auto seen = Seen(frame, other, at[0], at[1]);
                bool clear = true;  // no outline near it
                for (int i = 0; i < 9 && clear; ++i) clear = Seen(frame, other, at[0] + .025 * (i % 3 - 1), at[1] + .025 * (i / 3 - 1)).square == seen.square;
                const float should = Fine(seen), has = is[y * kFineWide + x];
                edge += clear && std::abs(has - is[y * kFineWide + x - 1]) > .45f;
                if (!clear || (other ? at[0] > .9 : at[0] < -.9)) continue;  // (a strip that only the made eye would have seen)
                wrong += has * should < 0 && std::abs(has) > .03f;
                // What the drawn eye's part leaves out. Without its own last picture the made eye has nothing there.
                if (!parts.Holds(drawn, at[0], .06)) {
                    ++strip, bare += std::abs(has) < .3f * std::abs(should);
                    if (!with_last) continue;
                }
                ++all, whole += std::abs(has - should) < .06f;
                if (!y || y + 1 == kFineHigh) rim = std::min(rim, std::abs(has / should));
            }
        }
        const auto percent = [&](unsigned count) { return 100. * count / all; };
        std::printf("frame %d: %.1f %% as it should be, %.2f %% of another thing, %u hard edges, at the upper and the lower rim %.2f of it, %u of %u bare beside the other's part\n",
                    frame, percent(whole), percent(wrong), edge, rim, bare, strip);
        Check(percent(whole) > 97, "it lies where the thing is that it belongs to");
        Check(percent(wrong) < .05, "never on a thing at another depth");
        Check(edge < 10, "and ends nowhere in an edge");
        Check(rim > .85f, "the rim of the eye has it as well");
        if (strip) Check(with_last ? bare < strip / 50 : bare > strip / 3, "and what only its own last picture had comes from there");
    }

    // Of a frame that is not the made eye's last one nothing is taken.
    auto game = Draw(gpu, 7, false, true, 2);
    game.frame.parts = parts.place;
    auto now = last[1];
    now.stops[1] = FineOf(gpu, parts, 7, 1);
    const auto one = Room(gpu), two = Room(gpu);
    const auto again = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, error);
    const auto first = Draw(gpu, 6, true, true, 0);
    Must(again->Record(gpu.list.Get(), first.picture.Get(), first.motion, first.frame, pair.Get(), made, error), "both");
    gpu.Finish();
    const render::EyeBuild::Lending old{&now, &last[0], 3, one.Get()}, none{&now, nullptr, 0, two.Get()};
    Must(build->Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair.Get(), made, error, &old), "with an old one");
    Must(again->Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair.Get(), made, error, &none), "without any");
    gpu.Finish();
    const auto a = ReadFine(gpu, one.Get()), b = ReadFine(gpu, two.Get());
    unsigned differ = 0;
    for (std::size_t i = 0; i < a.size(); ++i) differ += std::abs(a[i] - b[i]) > .1f;
    Check(differ < a.size() / 100, "an old picture of the eye is not taken for its last one");
}
