// A projected sign and the printed wall behind it, including the first turn of the head.
// Give these sequences their own software device. After several hundred earlier draws
// the shared device sometimes failed while mapping fresh transfers.
#include "eye_build_scene.h"

namespace {

// Both points of the crossing have to be visible in both eyes, also in
// their preceding draws. Test the full footprint of a bilinear sample.
// Coordinates are measured from the centre of the scored window.
double RequiredMargin(const TurnLens& w, const Point& at, const render::BuildEye& a, const render::BuildEye& b,
                      const render::BuildEye& c, const render::BuildEye& d) {
    const double z = 1 / (1 / w.wall + w.gap / (w.fx * w.ipd));
    double half = 0;
    for (const auto* ray : {&a, &b}) {
        const double f = (z + ray->position[2]) / (w.wall + ray->position[2]);
        const double px = ray->position[0] + (at.x - ray->position[0]) * f;
        for (const auto* eye : {&a, &b, &c, &d}) {
            const double x = px - eye->position[0], dz = -z - eye->position[2];
            const double depth = eye->forward[0] * x + eye->forward[2] * dz;
            if (depth <= 0 || std::abs(w.fy * at.y * f / depth - w.cy) > 95.5) return 1e6;
            const double off = w.fx * (eye->right[0] * x + eye->right[2] * dz) / depth - w.cx;
            half = std::max(half, std::abs(off) + .5);
        }
    }
    return half;
}

// Use only the interior whose mark is absent on the old wall ray. The light
// is at a quarter of the wall distance. The depth written by the game still
// belongs to the wall but the motion and fine map should follow the mark.
void TurnMaps(bench::Gpu& gpu, render::EyeBuild& build, ID3D12Resource* pair) {
    // Supply the original detail density in the central part of the wider view.
    constexpr float third = 1.f / 3;
    const Parts parts{"turn", {{{third, 0, third, 1}, {third, 0, third, 1}}}};
    // Reuse the fixed-size detail target and one mapped readback for all
    // cases. Each copy finishes on the queue before the CPU inspects it.
    const auto lent = Room(gpu);
    UINT64 totalBytes = 0;
    const auto layout = Layout(gpu, lent.Get(), totalBytes);
    const auto pitch = layout.Footprint.RowPitch;
    Must(layout.Footprint.Width == kFineWide && layout.Footprint.Height == kFineHigh &&
         pitch >= kFineWide && layout.Offset + UINT64{kFineHigh - 1} * pitch + kFineWide <= totalBytes, "detail readback covers the rows");
    const auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, totalBytes, D3D12_RESOURCE_STATE_COPY_DEST);
    void* mapped = nullptr;
    const HRESULT hr = readback->Map(0, nullptr, &mapped);
    if (FAILED(hr) || !mapped)
        std::printf("turn readback map %08lx device %08lx bytes %llu pitch %u\n", static_cast<unsigned long>(hr),
                    static_cast<unsigned long>(gpu.device->GetDeviceRemovedReason()), static_cast<unsigned long long>(totalBytes), pitch);
    Must(SUCCEEDED(hr) && mapped, "the turn detail readback is mapped");
    const auto* bytes = static_cast<const std::int8_t*>(mapped);
    bool detailOK = true, motionOK = true, depthOK = true;
    for (auto crop : {TurnWindow::Quarter, TurnWindow::Edge}) for (int direction : {-1, 1}) for (int jump : {6, 7}) {
        const bool edge = crop == TurnWindow::Edge;
        if (edge && (jump == 6) != (direction > 0)) continue;
        g_turnWindow = crop;
        const auto lens = WideLens();
        g_display = lens.wall;
        build.Restart();
        g_turnSign = direction;
        g_turnFrame = jump;
        std::array<render::PairMiddle, 2> last;
        render::EyeBuild::Made made;
        std::string error;
        for (int frame = 1; frame <= jump; ++frame) {
            const int drawn = frame % 2, side = 1 - drawn;
            auto game = Draw(gpu, frame, frame == 1 || !drawn, drawn == 1, frame == 1 ? 0 : frame == 2 ? 1 : 2);
            game.frame.parts = parts.place;
            render::PairMiddle now;
            now.width = kFineWide, now.height = kFineHigh;
            for (int i = 0; i < 2; ++i) {
                if (!game.frame.drawn[i]) continue;
                now.stops[i] = FineOf(gpu, parts, frame, i);
                now.has[i] = true;
                now.place[i] = parts.place[i];
            }
            const render::EyeBuild::Lending lending{&now, &last[side], game.frame.serial - 1, lent.Get()};
            Must(build.Record(gpu.list.Get(), game.picture.Get(), game.motion, game.frame, pair, made, error, &lending), "map on the first turn");
            gpu.Finish();
            last[drawn] = now;
            if (frame != jump) continue;
            Must(made.lent && made.motion.motion && made.motion.depth, "the projected stroke has maps");
            D3D12_TEXTURE_COPY_LOCATION from{lent.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
            D3D12_TEXTURE_COPY_LOCATION to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
            to.PlacedFootprint = layout;
            gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            gpu.Finish();
            const auto depth = gpu.Read(made.motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON);
            const auto motion = gpu.Read(made.motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
            const auto target = WindowEye(frame, side), peer = WindowEye(frame, drawn), prior = WindowEye(frame - 1, side);
            Must(made.motion.width && made.motion.height &&
                 depth.size() == motion.size() && motion.size() == 2ull * made.motion.width * made.motion.height, "both maps cover the crop");
            unsigned checked[2]{}, missed[2]{}, badDepth = 0, outside = 0, leaked = 0;
            double total[2]{}, worst[2]{}, horizontal = 0, vertical = 0;
            for (int map = 0; map < 2; ++map) {
                const UINT width = map ? made.motion.width : kFineWide, height = map ? made.motion.height : kFineHigh;
                for (UINT y = 0; y < height; ++y) {
                    if (y * kHigh / height < 10 || y * kHigh / height > 38) continue;
                    for (UINT x = 0; x < width; ++x) {
                        const double tangent = Across(x, width) * (map ? 1. : 1. / TurnColumns());
                        if (std::abs(tangent) * TurnColumns() > 1) continue;
                        const auto at = TurnSurface(target, tangent, Down(y, height));
                        const double a = std::abs(WindowRay(target, at, lens)), b = std::abs(WindowRay(peer, at, lens));
                        const double was = std::abs(WindowRay(prior, at, lens));
                        const bool core = a < 6.8 && std::abs(b - lens.gap) < 6.8 && was > 11.8;
                        const bool rim = b < 6.8 && std::abs(a - lens.gap) < 6.8 && std::abs(was - lens.gap) > 11.8;
                        if (!core && !rim) continue;
                        const double z = lens.wall * .25;
                        const double part = (z + target.position[2]) / (lens.wall + target.position[2]);
                        const double px = target.position[0] + (at.x - target.position[0]) * part - prior.position[0];
                        const double pz = -z - prior.position[2];
                        const double old = lens.fx * (prior.right[0] * px + prior.right[2] * pz) /
                                           (prior.forward[0] * px + prior.forward[2] * pz) - lens.cx;
                        if (edge && !map) {
                            // The full picture sees the mark, but only the part inside
                            // the previous crop can supply detail. Leave two pixels for filtering.
                            const double excess = std::abs(old) - .5 * kWide;
                            if (std::abs(excess) < 2) continue;
                            if (excess > 0) {
                                ++outside;
                                leaked += bytes[layout.Offset + y * pitch + x] != 0;
                                continue;
                            }
                        }
                        ++checked[map];
                        if (!map) {
                            const auto value = static_cast<float>(bytes[layout.Offset + y * pitch + x]) / 127 * render::kMostStops;
                            const double gap = std::abs(value - (core ? .35f : -.35f));
                            total[map] += gap;
                            worst[map] = std::max(worst[map], gap);
                            missed[map] += !(gap <= .035f);
                            continue;
                        }
                        const auto i = (y * 2 + static_cast<UINT>(side)) * width + x;
                        const double way = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[i])) * (side ? -1. : -.5);
                        const double down = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<std::uint16_t>(motion[i] >> 16)) * .5;
                        const double oldY = lens.cy - lens.fy * at.y * part / (prior.forward[0] * px + prior.forward[2] * pz);
                        const double dx = way * kWide * TurnColumns() - (old - tangent * 128 * TurnColumns());
                        const double dy = down * kHigh - (oldY + Down(y, height) * 128);
                        const double gap = std::hypot(dx, dy);
                        total[map] += gap;
                        worst[map] = std::max(worst[map], gap);
                        horizontal += dx;
                        vertical += dy;
                        missed[map] += !(gap <= .5);
                        float k;
                        std::memcpy(&k, &depth[i], 4);
                        badDepth += !(k > 0 && std::abs(kNear / k - at.away) <= .03 * at.away);
                    }
                }
            }
            if (edge) {
                std::printf("turn map edge %+d eye %d inside %u lost %u outside %u leaked %u\n",
                            direction, side, checked[0], missed[0], outside, leaked);
                Check(outside > 100 && !leaked, "the wall cannot lend detail to a stroke outside its previous crop");
            }
            std::printf("turn maps %+d eye %d detail %u lost %u motion %u lost %u depth %u\n",
                        direction, side, checked[0], missed[0], checked[1], missed[1], badDepth);
            if (checked[0] && checked[1])
                std::printf("turn error %+d eye %d stops mean %.5f max %.5f pixels mean %.4f max %.4f dx %+.4f dy %+.4f\n",
                            direction, side, total[0] / checked[0], worst[0], total[1] / checked[1], worst[1],
                            horizontal / checked[1], vertical / checked[1]);
            detailOK &= checked[0] > 100 && !missed[0];
            motionOK &= checked[1] > 60 && !missed[1];
            depthOK &= !badDepth;
        }
    }
    const D3D12_RANGE noWrites{};
    readback->Unmap(0, &noWrites);
    g_turnWindow = TurnWindow::Small;
    g_turnSign = g_turnFrame = 0;
    g_display = 0;
    Check(depthOK, "the game keeps the depth of the wall on the turn");
    Check(detailOK, "the fine map follows the projected foreground on the turn");
    Check(motionOK, "the motion of the projected foreground reaches its previous pixel");
}

}  // namespace

int main() {
    bench::Gpu gpu;
    std::string error;
    const auto build = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, error);
    Must(build != nullptr, "the passes are made");
    const auto pair = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    render::EyeBuild::Made made;
    const auto record = [&](const Drawn& drawn) {
        const bool done = build->Record(gpu.list.Get(), drawn.picture.Get(), drawn.motion, drawn.frame, pair.Get(), made, error);
        gpu.Finish();
        return done;
    };

    g_scene = Scene::Strand;
    build->PreferOwn(true);
    #include "eye_build_letters.inl"
    return 0;
}
