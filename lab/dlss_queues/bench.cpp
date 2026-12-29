#include "bench.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace queues {
namespace {

constexpr auto kRest = D3D12_RESOURCE_STATE_COMMON;  // where a texture lies when it goes from one queue to the other
constexpr auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
constexpr auto kDepth = D3D12_RESOURCE_STATE_DEPTH_WRITE;
constexpr UINT kGrain = 1024;

// The stamps of a frame, on whichever queue the work is.
enum Stamp : UINT { kBegin, kDrawing, kDrawn, kEnd, kDlss, kDlssDone };
UINT Slot(UINT frame, UINT stamp) { return frame * 8 + stamp; }

float Halton(UINT index, UINT base) {
    float value = 0, part = 1;
    for (++index; index; index /= base) value += (part /= static_cast<float>(base)) * static_cast<float>(index % base);
    return value;
}

void Jitter(UINT frame, float (&jitter)[2]) {
    jitter[0] = Halton(frame % 16, 2) - 0.5f;
    jitter[1] = Halton(frame % 16, 3) - 0.5f;
}

}  // namespace

const char* Name(Drawing drawing) { return drawing == Drawing::Pixels ? "pixels" : drawing == Drawing::Triangles ? "triangles" : "mixed"; }

Bench::Bench(Card& card, Upscaler& upscaler, const Shape& shape)
    : card_(card),
      upscaler_(upscaler),
      shape_(shape),
      direct_(card.device(), D3D12_COMMAND_LIST_TYPE_DIRECT, card.patience_ms()),
      compute_(card.device(), D3D12_COMMAND_LIST_TYPE_COMPUTE, card.patience_ms()) {
    const Sizes& size = shape.eye;
    constexpr auto kUav = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    for (Eye& eye : eyes_) {
        eye.colour = card.Texture(DXGI_FORMAT_R11G11B10_FLOAT, size.in_width, size.in_height, kUav);
        eye.depth = card.Texture(DXGI_FORMAT_R32_FLOAT, size.in_width, size.in_height, kUav);
        eye.motion = card.Texture(DXGI_FORMAT_R16G16_FLOAT, size.in_width, size.in_height, kUav);
        eye.out = card.Texture(DXGI_FORMAT_R11G11B10_FLOAT, size.out_width, size.out_height, kUav);
        eye.table = card.Textures({}, {eye.colour.Get(), eye.depth.Get(), eye.motion.Get()});
        const D3D12_RESOURCE_DESC desc = eye.out->GetDesc();
        UINT64 bytes = 0;
        card.device()->GetCopyableFootprints(&desc, 0, 1, 0, &layout_, nullptr, nullptr, &bytes);
        eye.read = card.Readback(bytes);
    }

    grain_ = card.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, kGrain, kGrain, kUav);
    light_ = card.Texture(DXGI_FORMAT_R11G11B10_FLOAT, shape.draw_width, shape.draw_height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
    surface_ = card.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, shape.draw_width, shape.draw_height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
    depth_ = card.Texture(DXGI_FORMAT_D32_FLOAT, shape.draw_width, shape.draw_height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, kRead);
    const D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2}, depths{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
    Must(SUCCEEDED(card.device()->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&targets_))) &&
             SUCCEEDED(card.device()->CreateDescriptorHeap(&depths, IID_PPV_ARGS(&depths_))),
         "room for the targets' names");
    auto name = targets_->GetCPUDescriptorHandleForHeapStart();
    card.device()->CreateRenderTargetView(light_.Get(), nullptr, name);
    name.ptr += card.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    card.device()->CreateRenderTargetView(surface_.Get(), nullptr, name);
    card.device()->CreateDepthStencilView(depth_.Get(), nullptr, depths_->GetCPUDescriptorHandleForHeapStart());

    grain_table_ = card.Textures({grain_.Get()}, {});
    const auto write = card.Textures({}, {grain_.Get()});
    auto* list = direct_.Open();
    Barrier(list, grain_.Get(), kRest, kWrite);
    card.Compute(list, card.noise.Get(), write, {});
    list->Dispatch(kGrain / 8, kGrain / 8, 1);
    Barrier(list, grain_.Get(), kWrite, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    direct_.Send();
    direct_.Idle();
}

void Bench::Idle() {
    direct_.Idle();
    compute_.Idle();
}

void Bench::Forget() {
    Idle();
    for (Eye& eye : eyes_)
        for (auto& feature : eye.features) feature.reset();
}

void Bench::Need(Lane& lane, UINT which, Eye& eye) {
    if (eye.features[which]) return;
    eye.features[which] = upscaler_.Make(lane.Open(), shape_.eye);
    lane.Send();
    lane.Idle();
}

void Bench::Prepare(ID3D12GraphicsCommandList* list, UINT frame, UINT eyes) {
    const Sizes& size = shape_.eye;
    Card::Constants constants{{size.in_width, size.in_height},
                              {static_cast<float>(size.out_width) / static_cast<float>(size.in_width),
                               static_cast<float>(size.out_height) / static_cast<float>(size.in_height)}};
    Jitter(frame, constants.jitter);
    const float now = static_cast<float>(frame), last = std::max(now - 1, 0.0f);
    constants.pan[0] = now * 1.7f, constants.pan[1] = now * 0.6f;
    constants.pan_before[0] = last * 1.7f, constants.pan_before[1] = last * 0.6f;
    for (UINT i = 0; i < eyes; ++i) {
        Eye& eye = eyes_[i];
        constants.eye = i;
        for (auto* texture : {eye.colour.Get(), eye.depth.Get(), eye.motion.Get()}) Barrier(list, texture, kRest, kWrite);
        card_.Compute(list, card_.inputs.Get(), eye.table, constants);
        list->Dispatch((size.in_width + 7) / 8, (size.in_height + 7) / 8, 1);
        for (auto* texture : {eye.colour.Get(), eye.depth.Get(), eye.motion.Get()}) Barrier(list, texture, kWrite, kRest);
    }
}

// What the queue does besides. The barriers behind it are what the game has too: nothing that reads the picture starts before it is drawn.
void Bench::Work(ID3D12GraphicsCommandList* list, const Plan& plan) {
    if (!plan.units) return;
    Barrier(list, light_.Get(), kRead, kTarget);
    Barrier(list, surface_.Get(), kRead, kTarget);
    Barrier(list, depth_.Get(), kRead, kDepth);
    const auto targets = targets_->GetCPUDescriptorHandleForHeapStart(), depth = depths_->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT view{0, 0, static_cast<float>(shape_.draw_width), static_cast<float>(shape_.draw_height), 0, 1};
    const D3D12_RECT all{0, 0, static_cast<LONG>(shape_.draw_width), static_cast<LONG>(shape_.draw_height)};
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);
    list->RSSetViewports(1, &view);
    list->RSSetScissorRects(1, &all);
    Card::Constants constants{{shape_.draw_width, shape_.draw_height}};
    for (UINT unit = 0; unit < plan.units; ++unit) {
        constants.frame = unit;
        const bool triangles = plan.drawing == Drawing::Triangles || (plan.drawing == Drawing::Mixed && unit % 2);
        if (triangles) list->OMSetRenderTargets(0, nullptr, FALSE, &depth);
        else list->OMSetRenderTargets(2, &targets, TRUE, &depth);
        card_.Draw(list, triangles ? card_.tiny.Get() : card_.heavy.Get(), grain_table_, constants);
        list->DrawInstanced(triangles ? shape_.triangles * 3 : 3, 1, 0, 0);
    }
    Barrier(list, light_.Get(), kTarget, kRead);
    Barrier(list, surface_.Get(), kTarget, kRead);
    Barrier(list, depth_.Get(), kDepth, kRead);
}

void Bench::Upscale(ID3D12GraphicsCommandList* list, UINT which, UINT frame, UINT i) {
    Eye& eye = eyes_[i];
    for (auto* texture : {eye.colour.Get(), eye.depth.Get(), eye.motion.Get()}) Barrier(list, texture, kRest, kRead);
    Barrier(list, eye.out.Get(), kRest, kWrite);
    Inputs inputs{eye.colour.Get(), eye.depth.Get(), eye.motion.Get(), {}, frame == 0};
    Jitter(frame, inputs.jitter);
    eye.features[which]->Run(list, inputs, eye.out.Get());
    for (auto* texture : {eye.colour.Get(), eye.depth.Get(), eye.motion.Get()}) Barrier(list, texture, kRead, kRest);
    Barrier(list, eye.out.Get(), kWrite, kRest);
}

Ran Bench::Run(const Plan& plan) {
    Must(plan.frames && plan.frames <= kFrames && plan.eyes && plan.eyes <= kEyes, "a plan the bench has room for");
    const bool split = plan.way == Way::Split, beside = plan.way == Way::Beside;
    const auto on_compute = [&](UINT eye) { return beside || (split && eye + 1 == plan.eyes); };
    for (UINT eye = 0; eye < plan.eyes; ++eye) Need(on_compute(eye) ? compute_ : direct_, on_compute(eye), eyes_[eye]);

    // A lane's DLSS in the list that is open there, with the time it took.
    const auto upscale = [&](Lane& lane, ID3D12GraphicsCommandList* list, UINT frame) {
        const bool compute = &lane == &compute_;
        lane.Stamp(Slot(frame, kDlss));
        for (UINT eye = 0; eye < plan.eyes; ++eye)
            if (on_compute(eye) == compute) Upscale(list, compute, frame, eye);
        lane.Stamp(Slot(frame, kDlssDone));
    };
    const auto send_compute = [&](UINT frame) {
        compute_.After(direct_);
        upscale(compute_, compute_.Open(), frame);
        compute_.Send();
    };

    for (UINT frame = 0; frame < plan.frames; ++frame) {
        if (Clock::now() > end_) throw OutOfTime{};
        auto* list = direct_.Open();
        direct_.Stamp(Slot(frame, kBegin));
        Prepare(list, frame, plan.eyes);
        direct_.Send();
        if (beside) send_compute(frame);

        list = direct_.Open();
        direct_.Stamp(Slot(frame, kDrawing));
        Work(list, plan);
        direct_.Stamp(Slot(frame, kDrawn));
        if (split) {
            direct_.Send();
            send_compute(frame);
            list = direct_.Open();
        }
        if (!beside) upscale(direct_, list, frame);
        direct_.Send();

        if (beside || split) direct_.After(compute_);
        list = direct_.Open();
        direct_.Stamp(Slot(frame, kEnd));
        if (plan.pictures && frame + 1 == plan.frames)
            for (UINT i = 0; i < plan.eyes; ++i) {
                D3D12_TEXTURE_COPY_LOCATION from{eyes_[i].out.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
                D3D12_TEXTURE_COPY_LOCATION to{eyes_[i].read.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
                to.PlacedFootprint = layout_;
                Barrier(list, from.pResource, kRest, D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
                Barrier(list, from.pResource, D3D12_RESOURCE_STATE_COPY_SOURCE, kRest);
            }
        direct_.Send();
    }
    Idle();

    Ran ran;
    for (UINT frame = 0; frame < plan.frames; ++frame) {
        const auto us = [&](const Lane& lane, UINT from, UINT to) { return lane.Us(Slot(frame, from), Slot(frame, to)); };
        ran.times.push_back({us(direct_, kBegin, kEnd), us(direct_, kDrawing, kDrawn), us(beside ? compute_ : direct_, kDlss, kDlssDone)});
        if (split) ran.times.back().dlss = std::max(ran.times.back().dlss, us(compute_, kDlss, kDlssDone));
    }
    if (plan.pictures)
        for (UINT i = 0; i < plan.eyes; ++i) {
            Picture picture{shape_.eye.out_width, shape_.eye.out_height, {}};
            picture.pixels.resize(std::size_t{picture.width} * picture.height);
            const std::uint8_t* bytes = nullptr;
            Must(SUCCEEDED(eyes_[i].read->Map(0, nullptr, reinterpret_cast<void**>(const_cast<std::uint8_t**>(&bytes)))), "the picture can be read");
            for (UINT y = 0; y < picture.height; ++y)
                std::memcpy(&picture.pixels[std::size_t{y} * picture.width], bytes + layout_.Offset + std::size_t{y} * layout_.Footprint.RowPitch,
                            std::size_t{picture.width} * 4);
            const D3D12_RANGE nothing{};
            eyes_[i].read->Unmap(0, &nothing);
            ran.pictures.push_back(std::move(picture));
        }
    return ran;
}

// Grows in small steps: a card that is slower than thought never gets a list that Windows would give up on.
UINT Bench::Units(Drawing drawing, double us) {
    UINT units = 2;
    for (int step = 0; step < 8; ++step) {
        Plan plan{Way::After, 1, drawing, units, 6};
        std::vector<double> took;
        for (const Time& time : Run(plan).times) took.push_back(time.drawing);
        const double each = std::max(Median(took), 1.0) / units;
        const double wanted = std::clamp(us / each, 1.0, units * 4.0);
        const UINT next = std::clamp(static_cast<UINT>(std::lround(wanted / 2)) * 2, 2u, 1000u);  // even, so mixed is half and half
        if (next == units) break;
        units = next;
    }
    return units;
}

}  // namespace queues
