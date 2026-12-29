// Does a private right motion tile contain exactly the packed half-float bits? Software D3D12 only.
#include "decima/dlss.h"
#include "render/eye_output.h"

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

#include "../render/region_bench.h"

namespace {

using bench::Must;
using bench::Pixel;
using decima::dlss::Eye;
using decima::dlss::Size;

constexpr auto kRead = D3D12_RESOURCE_STATES(render::kEyeInputState | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
constexpr auto kMotion = DXGI_FORMAT_R16G16_FLOAT;
constexpr Pixel kGuard = 0x5555aaaau;

struct Case {
    Size shown, drawn;  // packed
    render::EyePlace expected;
    bool with_hint;
    bool reuse_full = false;
};

// Each channel identifies a coordinate. Exercise raw half encodings that a numeric comparison could miss.
Pixel Pattern(UINT x, UINT y, const render::EyePlace& tile) {
    if (x == tile.left && y == 0) return 0x80000000u;  // opposite signed zeros
    if (x == tile.left + tile.width - 1 && y == 0) return 0x80010001u;  // subnormals
    if (x == tile.left && y == tile.height - 1) return 0xfc007c00u;  // infinities
    if (x == tile.left + tile.width - 1 && y == tile.height - 1) return 0x7e35fe49u;  // NaN payloads
    return ((0xb400u ^ y) << 16) | (0x3400u ^ x);
}

// The upload, packed readbacks and private readback each have their own footprint. The last row may end at its last texel.
struct Transfer {
    bench::ComPtr<ID3D12Resource> buffer;
    D3D12_TEXTURE_COPY_LOCATION memory{};
    D3D12_TEXTURE_COPY_LOCATION texture{};
    std::uint8_t* data = nullptr;

    Transfer(bench::Gpu& gpu, ID3D12Resource* image, bool upload) {
        const auto desc = image->GetDesc();
        auto& layout = memory.PlacedFootprint;
        UINT rows = 0;
        UINT64 bytes = 0, total = 0;
        gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, &rows, &bytes, &total);
        const auto& shape = layout.Footprint;
        const UINT stride = desc.Format == DXGI_FORMAT_R8_UNORM ? 1u : 4u;
        Must((desc.Format == kMotion || desc.Format == DXGI_FORMAT_R8_UNORM) && shape.Format == desc.Format &&
                 shape.Width == desc.Width && shape.Height == desc.Height && shape.Depth == 1 &&
                 rows == desc.Height && rows && bytes == desc.Width * stride && shape.RowPitch >= bytes &&
                 shape.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0 && total != UINT64_MAX &&
                 layout.Offset + UINT64(rows - 1) * shape.RowPitch + bytes <= total, "valid rows and footprint");
        buffer = upload ? gpu.Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ)
                        : gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
        memory.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        memory.pResource = buffer.Get();
        texture.pResource = image;
        texture.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        texture.SubresourceIndex = 0;
    }

    UINT Pitch() const { return memory.PlacedFootprint.Footprint.RowPitch; }
    std::uint8_t* Row(UINT y) const { return data + memory.PlacedFootprint.Offset + UINT64(y) * Pitch(); }

    void Map(bool upload) {
        D3D12_RANGE empty{};
        Must(SUCCEEDED(buffer->Map(0, upload ? &empty : nullptr, reinterpret_cast<void**>(&data))), "map transfer");
    }

    void Fill(bench::Gpu& gpu, D3D12_RESOURCE_STATES state, const render::EyePlace* tile = nullptr) {
        const auto& shape = memory.PlacedFootprint.Footprint;
        Map(true);
        for (UINT y = 0; y < shape.Height; ++y) {
            auto* row = Row(y);
            if (shape.Format == DXGI_FORMAT_R8_UNORM) {
                std::memset(row, 0x5a, shape.Width);
                continue;
            }
            for (UINT x = 0; x < shape.Width; ++x) {
                const Pixel bits = tile ? Pattern(x, y, *tile) : kGuard;
                std::memcpy(row + x * sizeof bits, &bits, sizeof bits);
            }
        }
        buffer->Unmap(0, nullptr);
        data = nullptr;
        gpu.Barrier(texture.pResource, state, D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.list->CopyTextureRegion(&texture, 0, 0, 0, &memory, nullptr);
        gpu.Barrier(texture.pResource, D3D12_RESOURCE_STATE_COPY_DEST, state);
    }

    void Snapshot(bench::Gpu& gpu, D3D12_RESOURCE_STATES state) {
        gpu.Barrier(texture.pResource, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        gpu.list->CopyTextureRegion(&memory, 0, 0, 0, &texture, nullptr);
        gpu.Barrier(texture.pResource, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    }

    Pixel At(UINT x, UINT y) const {
        Pixel bits;
        std::memcpy(&bits, Row(y) + x * sizeof bits, sizeof bits);
        return bits;
    }

    ~Transfer() {
        D3D12_RANGE empty{};
        if (data) buffer->Unmap(0, &empty);
    }
};

// One submission. A timeout or failed signal ends this test process before mapping or releasing in-flight resources.
void Complete(bench::Gpu& gpu) {
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Must(done && SUCCEEDED(gpu.list->Close()), "close the WARP list");
    ID3D12CommandList* lists[]{gpu.list.Get()};
    gpu.queue->ExecuteCommandLists(1, lists);
    Must(SUCCEEDED(gpu.queue->Signal(gpu.fence.Get(), 1)) && SUCCEEDED(gpu.fence->SetEventOnCompletion(1, done)) &&
             WaitForSingleObject(done, 10000) == WAIT_OBJECT_0 && gpu.fence->GetCompletedValue() == 1 &&
             SUCCEEDED(gpu.device->GetDeviceRemovedReason()), "WARP completed this submission");
    CloseHandle(done);
}

void Equal(Pixel got, Pixel expected, UINT x, UINT y, const char* where) {
    if (got == expected) return;
    std::printf("%s (%u,%u) expected %08x got %08x\n", where, x, y, expected, got);
    Must(false, "motion bit mismatch");
}

void Probe(const Case& sample) {
    bench::Gpu gpu;
    std::string why;
    const auto width = static_cast<UINT>(sample.shown.width), height = static_cast<UINT>(sample.shown.height);
    const auto right = decima::dlss::TileOf(sample.drawn, sample.shown, Eye::Right);
    const render::EyePlace from{static_cast<UINT>(right.drawn_left), static_cast<UINT>(right.drawn.width),
                                static_cast<UINT>(right.drawn.height)};
    const auto& tile = sample.expected;
    Must(from.left == tile.left && from.width == tile.width && from.height == tile.height &&
             tile.left + tile.width <= width && tile.height <= height, "right origin and active extent in drawn pixels");

    const auto packed = gpu.Texture(kMotion, width, height, D3D12_RESOURCE_FLAG_NONE, kRead);
    // One scale change guarantees a guard on both axes even if fresh allocations ever fit the active tile exactly.
    ID3D12Resource* previous = nullptr;
    if (sample.reuse_full) {
        const render::EyePlace full{static_cast<UINT>(right.shown_left), static_cast<UINT>(right.shown.width),
                                    static_cast<UINT>(right.shown.height)};
        previous = render::EyeInput(packed.Get(), full, why);
        Must(previous && full.width > tile.width && full.height > tile.height, "start at full scale");
    }
    auto* eye = render::EyeInput(packed.Get(), from, why);
    Must(eye && eye != packed.Get() && (!previous || eye == previous), "separate motion texture, reused at smaller scale");
    const auto desc = eye->GetDesc();
    Must(desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Format == kMotion &&
             desc.SampleDesc.Count == 1 && desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
             desc.Width >= tile.width && desc.Height >= tile.height, "the private texture fits the right motion tile");
    const auto private_width = static_cast<UINT>(desc.Width), private_height = desc.Height;
    Must(!previous || (private_width > tile.width && private_height > tile.height), "room for right and bottom guards");
    Must(!render::EyeInput(packed.Get(), {tile.left, 0, tile.height}, why) &&
             !render::EyeInput(packed.Get(), {tile.left, tile.width, 0}, why) &&
             !render::EyeInput(packed.Get(), {width - tile.width + 1, tile.width, tile.height}, why) &&
             !render::EyeInput(packed.Get(), {tile.left, tile.width, height + 1}, why) &&
             !render::EyeInput(packed.Get(), {tile.left, UINT_MAX, tile.height}, why) &&
             render::EyeInput(packed.Get(), from, why) == eye, "reject out-of-bounds boxes before reuse");

    Transfer source(gpu, packed.Get(), true), guard(gpu, eye, true);
    source.Fill(gpu, kRead, &tile);
    guard.Fill(gpu, render::kEyeInputState);
    Transfer before(gpu, packed.Get(), false), after(gpu, eye, false), retained(gpu, packed.Get(), false);
    bench::ComPtr<ID3D12Resource> mask;
    std::optional<Transfer> marks;
    render::EyeSource hint{};
    if (sample.with_hint) {
        mask = gpu.Texture(DXGI_FORMAT_R8_UNORM, width, height, D3D12_RESOURCE_FLAG_NONE, kRead);
        marks.emplace(gpu, mask.Get(), true);
        marks->Fill(gpu, kRead);
        hint = {render::EyeHint(mask.Get(), from, width, height, kRead, why), mask.Get(), kRead};
        Must(hint.eye && hint.eye != eye, "a distinct R8 hint in the same copy batch");
    }

    before.Snapshot(gpu, kRead);
    render::TakeFromPlace(gpu.list.Get(), from, {eye, packed.Get(), kRead}, hint);
    const auto args = decima::dlss::Alone({}, right, {}, {eye, render::kEyeInputState}, {hint.eye, render::kEyeInputState});
    Must(args.motion() == decima::dlss::Picture{eye, render::kEyeInputState} && args.hint().resource == hint.eye,
         "the right evaluation receives the private motion texture and its restored state");
    after.Snapshot(gpu, render::kEyeInputState);
    retained.Snapshot(gpu, kRead);
    Complete(gpu);

    before.Map(false);
    after.Map(false);
    retained.Map(false);
    std::printf("packed %ux%u right %u+%ux%u private %ux%u pitches %u/%u R8=%u\n", width, height, tile.left, tile.width,
                tile.height, private_width, private_height, before.Pitch(), after.Pitch(), static_cast<unsigned>(sample.with_hint));
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            Equal(before.At(x, y), Pattern(x, y, tile), x, y, "packed before");
            Equal(retained.At(x, y), before.At(x, y), x, y, "packed after");
        }
    }
    for (UINT y = 0; y < private_height; ++y) {
        for (UINT x = 0; x < private_width; ++x) {
            const bool active = x < tile.width && y < tile.height;
            Equal(after.At(x, y), active ? before.At(tile.left + x, y) : kGuard, x, y, active ? "right" : "guard");
        }
    }
    std::printf("ok: %u active vectors, %u guard pixels, %u packed pixels\n", tile.width * tile.height,
                private_width * private_height - tile.width * tile.height, width * height);
}

}  // namespace

int main() {
    Probe({{152, 13}, {152, 13}, {72, 80, 13}, false});  // uneven split, padded rows, touches both edges
    Probe({{3072, 1728}, {1840, 1040}, {920, 920, 1040}, true, true});  // Balanced after a full-size allocation
    Probe({{3584, 2016}, {2144, 1208}, {1072, 1072, 1208}, true});  // Detail on first use
}
