// What frame_warp_tests.cpp draws and how it has a picture made: a square in front of a wall, on software D3D12.
#pragma once

#include "render/frame_warp.h"
#include "render/gpu_work.h"
#include "render/keep_on_card.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "region_bench.h"

namespace {

using bench::Check;
using bench::Must;
using bench::Pixel;
constexpr UINT kEye = 160, kHeight = 96;
constexpr int kSquare = 28, kTop = 34;
constexpr float kNear = .1f, kWall = 20, kClose = 1;  // metres
constexpr Pixel kRed = bench::Bytes(230, 20, 20, 255);

// Where the square stands in each eye, and how far it came since the pair before, in pixels to the right.
struct Scene {
    std::array<int, 2> left;
    std::array<int, 2> came;
};
bool Inside(const Scene& scene, int eye, int x, int y, int grow = 0) {
    return x >= scene.left[eye] - grow && x < scene.left[eye] + kSquare + grow && y >= kTop - grow && y < kTop + kSquare + grow;
}
Pixel Wall(int eye, int x, int y) { return bench::Bytes(40, 60 + static_cast<unsigned>(x) / 2, 60 + static_cast<unsigned>(y), eye ? 255 : 254); }

struct Drawn {
    bench::ComPtr<ID3D12Resource> picture;
    render::PairMotion motion;
};

// `drawn` and `high`: the part of its targets that the game drew each eye into. `wall`: how far the wall came since the pair before, in pixels to the right.
Drawn Draw(bench::Gpu& gpu, const Scene& scene, UINT drawn = kEye, UINT high = kHeight, float wall = 0) {
    std::vector<Pixel> picture(kEye * 2 * kHeight), depth(picture.size()), motion(picture.size());
    for (int y = 0; y < static_cast<int>(kHeight); ++y) {
        for (int x = 0; x < static_cast<int>(kEye) * 2; ++x) {
            const int eye = x / static_cast<int>(kEye), at = x % static_cast<int>(kEye);
            const bool square = Inside(scene, eye, at, y);
            const auto i = static_cast<std::size_t>(y) * kEye * 2 + static_cast<std::size_t>(x);
            picture[i] = square ? kRed : Wall(eye, at, y);
            const float near_over = kNear / (square ? kClose : kWall);
            std::memcpy(&depth[i], &near_over, 4);
            // As the game writes it: from here back to the pair before, and the right eye's counts twice as much.
            const float back = -(square ? static_cast<float>(scene.came[eye]) : wall) / kEye;
            motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(back / (eye ? -1.f : -.5f));
        }
    }
    if (drawn != kEye || high != kHeight) {
        auto far_from = depth, moved = motion;
        std::ranges::fill(depth, 0), std::ranges::fill(motion, 0);
        for (UINT y = 0; y < high; ++y)
            for (UINT x = 0; x < drawn * 2; ++x) {
                const auto from = std::size_t{(2 * y + 1) * kHeight / (2 * high)} * kEye * 2 + x / drawn * kEye + (2 * (x % drawn) + 1) * kEye / (2 * drawn);
                depth[std::size_t{y} * kEye * 2 + x] = far_from[from], motion[std::size_t{y} * kEye * 2 + x] = moved[from];
            }
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    return {gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, picture, D3D12_RESOURCE_STATE_COPY_DEST),
            {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kEye * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kEye * 2, motion, shared), drawn, high}};
}

// The eyes see 45 degrees to each side, and the head went `way` metres to the right and `closer` metres forward since the pair before.
render::WarpEyes Eyes(float way, float closer) {
    constexpr float up = static_cast<float>(kHeight) / kEye;
    constexpr std::array<float, 4> span{-1, 1, -up, up};
    const render::WarpEye eye{span, span, kNear, span, span, {1, 0, 0, way, 0, 1, 0, 0, 0, 0, 1, -closer}};
    return {eye, eye};
}

// Where his body is, how far his neck has gone on by the time that the picture is seen, and how far the camera went to the right since the pair before,
// his walk in it. 0: nobody knows.
struct Body {
    render::WarpBody at{};
    std::array<float, 3> neck{};
    float walked = 0;
    float ridden = 0;  // ... and how far into the view, his ride
    bool dirty = false;  // the passes' own memory holds something from the start
};

// After a picture that differs from an earlier run's (bench::Gpu::Read): keeps all that led to it, and the same of that picture made once more.
void Trace(bench::Gpu& gpu, const render::FrameWarp& warp, const Drawn& a, const Drawn& b, const std::function<void()>& again) {
    if (!gpu.odd) return;
    --gpu.reads;
    warp.Own([&](const char* what, UINT eye, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) { gpu.Keep(std::string(what) + (eye ? "-right" : "-left"), texture, state); });
    for (const auto* pair : {&a, &b}) {
        const std::string which = pair == &a ? "before" : "newest";
        gpu.Keep("game-picture-" + which, pair->picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.Keep("game-depth-" + which, pair->motion.depth.Get(), D3D12_RESOURCE_STATE_COMMON), gpu.Keep("game-motion-" + which, pair->motion.motion.Get(), D3D12_RESOURCE_STATE_COMMON);
    }
    if (gpu.odd == 1) gpu.odd = 2, again(), gpu.odd = 0;
    else ++gpu.reads;
}

// The field has a texel for each pixel here, so what is looked at is where things go; `most` makes it a coarser one, as the mod does.
[[maybe_unused]] std::vector<Pixel> Between(bench::Gpu& gpu, const Drawn& a, const Drawn& b, float way, float part, float closer = 0, double most = 1,
                           std::array<float, 3> later = {}, std::array<float, 3> came = {}, const Body& body = {},
                           ID3D12CommandQueue* beside = nullptr) {
    std::string error;
    auto eyes = Eyes(way, closer);
    for (auto& eye : eyes) {
        eye.came = came, eye.body = body.at;
        // (the camera's whole way to the right, as a move of what stands: in pixels, for each 1 of depth)
        if (body.ridden != 0) {
            const float on = body.ridden / kNear;
            eye.camera = {1, 0, 0, on * (kEye / 2), 0, 1, 0, on * (kHeight / 2), 0, 0, 1, on};
        }
        if (body.walked != 0) {
            if (!body.ridden) eye.camera = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
            eye.camera[3] += body.walked * (kEye / 2) / kNear;
        }
    }
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), beside ? beside : gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS, kEye * 2, kHeight, error, most);
    Must(warp != nullptr, "the passes are made");
    const auto dirt = body.dirty ? gpu.Picture(DXGI_FORMAT_R32_UINT, kEye, std::vector<Pixel>(kEye * kHeight, 0xfff00000), D3D12_RESOURCE_STATE_COPY_SOURCE) : nullptr;
    const auto record = [&](ID3D12GraphicsCommandList* list) {
        Check(!warp->RecordPicture(list, a.picture.Get(), b.picture.Get(), part, error), "nothing is made before both pairs gave their motion");
        Must(warp->RecordMotion(list, a.motion, eyes, nullptr, nullptr, error) &&
                 warp->RecordMotion(list, b.motion, eyes, a.picture.Get(), b.picture.Get(), error),
             "the motion of two pairs");
        if (body.dirty) warp->Own([&](const char* what, UINT, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
            if (std::string_view(what) != "landed") return;
            gpu.Barrier(texture, state, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(texture, dirt.Get());
            gpu.Barrier(texture, D3D12_RESOURCE_STATE_COPY_DEST, state);
        });
        Must(warp->RecordPicture(list, a.picture.Get(), b.picture.Get(), part, error, nullptr, {{later, later}, {body.neck, body.neck}}), "a picture between them");
    };
    if (!beside) record(gpu.list.Get());
    if (beside) {
        const auto work = render::GpuWork::Create(gpu.device.Get(), beside, error);
        Must(work && work->Run(record, error), "the compute queue takes the list");
        work->Wait();
        Must(work->retired(), "and is done with it before anybody reads the picture");
    }
    gpu.Finish();
    auto picture = gpu.Read(warp->picture(), D3D12_RESOURCE_STATE_COPY_DEST);
    Trace(gpu, *warp, a, b, [&] { Between(gpu, a, b, way, part, closer, most, later, came, body, beside); });
    return picture;
}

[[maybe_unused]] std::vector<Pixel> Between(bench::Gpu& gpu, const Scene& before, const Scene& newest, float way, float part) {
    return Between(gpu, Draw(gpu, before), Draw(gpu, newest), way, part);
}

}  // namespace
