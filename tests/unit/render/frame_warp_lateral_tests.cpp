// Outside a ride. A coloured light stays on a moving panel. A turn of the game camera leaves the paint of a wall alone.
#include "frame_warp_bench.h"

namespace {
constexpr float kFocus = 80.f, kMiddle = 48.f, kScreen = 2.56f;

struct Hit {
    Pixel colour;
    float z, dx, dy = 0;
};

template <class Show>
Drawn Picture(bench::Gpu& gpu, Show show) {
    std::vector<Pixel> colour(kEye * 2 * kHeight), depth(colour.size()), motion(colour.size());
    for (std::size_t i = 0; i < colour.size(); ++i) {
        const int eye = static_cast<int>(i / kEye % 2);
        const Hit h = show(eye, static_cast<float>(i % kEye) + .5f, static_cast<float>(i / kEye / 2) + .5f);
        colour[i] = h.colour;
        const float d = kNear / h.z;
        std::memcpy(&depth[i], &d, 4);
        motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(-h.dx / kEye / (eye ? -1.f : -.5f)) |
                    static_cast<Pixel>(DirectX::PackedVector::XMConvertFloatToHalf(-h.dy / kHeight / .5f)) << 16;
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, colour, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), kEye, kHeight}};
}

// A turn of the camera in the game. The head in tracking space has not moved. At zero the camera is known to be still.
std::array<float, 12> Turn(float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return {c - s, 0, 2 * kFocus * s, 0, -kMiddle * s / kFocus, 1, kMiddle * (c - 1 + s), 0,
            -s / kFocus, 0, c + s, 0};
}

std::vector<Pixel> Make(bench::Gpu& gpu, const Drawn& a, const Drawn& b, float angle) {
    std::string error;
    auto eyes = Eyes(0, 0);
    for (auto& eye : eyes) eye.camera = Turn(angle);
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, .6);
    Must(warp != nullptr, "lateral control has a frame generator");
    auto* list = gpu.list.Get();
    Must(warp->RecordMotion(list, a.motion, eyes, nullptr, nullptr, error) &&
         warp->RecordMotion(list, b.motion, eyes, a.picture.Get(), b.picture.Get(), error) &&
         warp->RecordPicture(list, a.picture.Get(), b.picture.Get(), .5f, error), "two valid pairs and one half step");
    gpu.Finish();
    return gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
}

// A sliding shutter and its paint go past a cyan spot from a fixed projector. The lit area is on bare material.
Hit Screen(int eye, float x, float y, float travel, float speed, bool lit) {
    const float place = x + (eye ? 1.f : -1.f), material = place - travel;
    if (material < 6 || material >= 154 || y < 8 || y >= 88) return {bench::Bytes(30, 30, 30, 255), kWall, 0};
    const bool stripe = std::abs(material - 43) < 6;
    const unsigned grain = static_cast<unsigned>(std::floor(material / 5) + std::floor(y / 3)) % 7;
    const bool light = lit && std::abs(place - 80) < 6;
    const Pixel colour = light ? bench::Bytes(54, 206, 224, 255) : stripe ? bench::Bytes(175, 54, 35, 255) :
                                 bench::Bytes(54 + grain, 86 + grain, 120 + grain, 255);
    return {colour, kScreen, speed};
}

bool Shutter(bench::Gpu& gpu, float speed, bool lit) {
    const auto draw = [&](float t) {
        return Picture(gpu, [=](int eye, float x, float y) { return Screen(eye, x, y, t * speed, speed, lit); });
    };
    const auto a = draw(0), b = draw(1);
    const auto out = Make(gpu, a, b, 0);
    bool pass = true;
    for (int eye = 0; eye < 2; ++eye) {
        unsigned core = 0, missed = 0, stray = 0, stripe = 0, paint = 0;
        for (int y = 20; y < 76; ++y) for (int x = 24; x < 130; ++x) {
            const auto px = out[static_cast<std::size_t>(2 * y + eye) * kEye + static_cast<unsigned>(x)];
            const auto r = bench::Channel(px, 0), g = bench::Channel(px, 1), b0 = bench::Channel(px, 2);
            const bool cyan = r < 80 && g >= 177 && b0 >= 195;
            const float p = static_cast<float>(x) + .5f + (eye ? 1.f : -1.f);
            const float lamp = std::abs(p - 80), mark = std::abs(p - .5f * speed - 43);
            if (lamp < 4) ++core, missed += cyan != lit;
            if (lamp > 8) stray += cyan;
            if (mark < 4) ++stripe, paint += !(r > 130 && g < 90 && b0 < 80);
        }
        std::printf("SLIDE45 %.0f %s side %d cyan missed %u/%u ghosts %u paint missed %u/%u\n",
                    speed, lit ? "light" : "plain", eye, missed, core, stray, paint, stripe);
        pass &= core == 448 && stripe == 448 && missed * 16 <= core && stray * 16 <= core && paint * 16 <= stripe;
    }
    return pass;
}

// The same shutter on a second vehicle travelling forward with the observer.
// Its depth stays at 2.56 m during forward or backward travel. Both the
// projector and the bare material underneath it have red between 54 and 60.
// Scaling all channels as for a shadow on the road adds red from nowhere.
bool Alongside(bench::Gpu& gpu, float speed, float ahead) {
    const auto draw = [&](float t) {
        return Picture(gpu, [=](int eye, float x, float y) { return Screen(eye, x, y, t * speed, speed, true); });
    };
    const auto a = draw(0), b = draw(1);
    Body body;
    body.walked = speed > 0 ? -.5f : .5f;
    body.ridden = ahead;
    const auto out = Between(gpu, a, b, 0, .5f, 0, .6, {}, {}, body);
    unsigned core = 0, added = 0, cyan = 0, stripe = 0, paint = 0, stray = 0;
    for (int eye = 0; eye < 2; ++eye) for (int y = 20; y < 76; ++y) for (int x = 24; x < 130; ++x) {
        const float place = static_cast<float>(x) + .5f + (eye ? 1.f : -1.f);
        const auto px = out[static_cast<std::size_t>(2 * y + eye) * kEye + static_cast<unsigned>(x)];
        const auto r = bench::Channel(px, 0), g = bench::Channel(px, 1), b0 = bench::Channel(px, 2);
        const bool light = r < 80 && g >= 177 && b0 >= 195;
        if (std::abs(place - 80) < 4) ++core, added += r > 80, cyan += light;
        if (std::abs(place - 80) > 8) stray += light;
        if (std::abs(place - .5f * speed - 43) < 4) ++stripe, paint += !(r > 130 && g < 90 && b0 < 80);
    }
    std::printf("ALONGSIDE %.0f ahead %.2f red added %u/%u cyan %u ghosts %u paint missed %u/%u\n",
                speed, ahead, added, core, cyan, stray, paint, stripe);
    // A vanished cyan spot would also leave no extra red and no ghost.
    Check(core == 896 && (core - cyan) * 16 <= core, "the fixed cyan projection remains visible on the moving shutter");
    return core == 896 && stripe == 896 && added * 16 <= core && stray * 16 <= core && paint * 16 <= stripe;
}

// A fixed painted wall. Each ray hits the same plane at Z = kScreen. For a positive turn a mark goes to the left.
float PlaceOnWall(int eye, float x, float angle) {
    const float u = (x - kFocus) / kFocus, c = std::cos(angle), s = std::sin(angle);
    return kFocus * (1 + (c * u + s) / (c - s * u)) + (eye ? 1.f : -1.f);
}

bool Pan(bench::Gpu& gpu, float turn) {
    const auto draw = [&](float angle) {
        return Picture(gpu, [=](int eye, float x, float y) {
            const float u = (x - kFocus) / kFocus;
            const float z = kScreen / (std::cos(angle) - std::sin(angle) * u);
            const float place = PlaceOnWall(eye, x, angle);
            const bool paint = std::abs(place - 52) < 8 || std::abs(place - 107) < 10;
            const float before = PlaceOnWall(0, x, turn) + 1, down = (y - kMiddle) / (std::cos(turn) - std::sin(turn) * u);
            return Hit{paint ? bench::Bytes(55, 84, 75, 255) : bench::Bytes(210, 179, 155, 255),
                       z, x - before, y - kMiddle - down};
        });
    };
    const auto a = draw(0), b = draw(turn);
    const auto out = Make(gpu, a, b, turn);
    bool pass = true;
    for (int eye = 0; eye < 2; ++eye) {
        unsigned core = 0, lost = 0, extra = 0;
        for (int y = 20; y < 76; ++y) for (int x = 24; x < 136; ++x) {
            const float at = PlaceOnWall(eye, static_cast<float>(x) + .5f, turn * .5f);
            const float edge = std::min(std::abs(at - 52) - 8, std::abs(at - 107) - 10);
            if (std::abs(edge) < 2) continue;
            const auto px = out[static_cast<std::size_t>(2 * y + eye) * kEye + static_cast<unsigned>(x)];
            const unsigned r = bench::Channel(px, 0);
            if (edge < 0) ++core, lost += r > 110;
            else extra += r < 160;
        }
        std::printf("PAN45 %.3f side %d paint %u lost %u extra %u\n", turn, eye, core, lost, extra);
        pass &= core >= 1200 && (lost + extra) * 32 <= core;
    }
    return pass;
}
}  // namespace

int main() {
    bench::Gpu gpu;
    bool plain = true, lit = true, pan = true, alongside = true;
    for (const float direction : {1.f, -1.f}) {
        plain &= Shutter(gpu, direction * 18, false);
        lit &= Shutter(gpu, direction * 18, true);
        pan &= Pan(gpu, direction * .104719755f);
        // At this depth 12 cm moves the road by 4.7%, between the old 2.5% cutoff and the 6% surface tolerance.
        for (const float ahead : {.2f, .12f, -.12f, -.2f}) alongside &= Alongside(gpu, direction * 18, ahead);
    }
    Check(alongside, "a moving camera preserves the shutter paint and adds no red to the projection");
    Check(plain, "a moving panel keeps its paint under a fixed camera");
    Check(pan, "a static painted wall stays single through a six-degree turn of the game camera");
    Check(lit, "a fixed cyan projection keeps its hue while the painted panel slides past");
    return 0;
}
