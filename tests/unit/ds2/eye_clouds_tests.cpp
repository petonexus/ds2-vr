// What the left eye's call does to the two cloud pictures of the game: the band it needs stands at their left edge while the
// pass would run, and the edge is back when the call is over. A software command list, fake textures and views of the game.
#include "ds2/eye_clouds.h"

#include <array>
#include <atomic>
#include <string>
#include <vector>

#include "../render/region_bench.h"

namespace {

using bench::Check;
using Microsoft::WRL::ComPtr;

constexpr UINT kWidth = 64, kHeight = 8, kTarget = 128;
constexpr auto kReads = D3D12_RESOURCE_STATES(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
std::vector<std::string> g_log;
unsigned g_finds = 0;

void Log(const char* line) { g_log.emplace_back(line); }
const std::atomic<double>* Value(const char*, double initial) {
    static std::atomic<double> value{initial};
    return &value;
}

template <class T>
void Put(void* base, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(base) + offset, &value, sizeof value);
}

// A texture of the game, with the resource it holds as the game keeps it: the slot's second word points to an object that holds
// the resource.
struct Texture {
    std::vector<std::byte> bytes = std::vector<std::byte>(0x180);
    std::array<void*, 2> holder{};
    Texture(ID3D12Resource* resource, UINT width, UINT height) {
        holder[1] = resource;
        Put(bytes.data(), 0x2C, width | (height << 15));
        Put(bytes.data(), 0x30, std::uint32_t{1});
        Put(bytes.data(), 0x88, static_cast<const void*>(holder.data()));
    }
    const void* get() const { return bytes.data(); }
};

struct View {
    std::vector<std::byte> bytes = std::vector<std::byte>(0x6460);
    View(std::int32_t index, float left, float right, std::int32_t from, std::int32_t to) {
        Put(bytes.data(), 0x70, left);
        Put(bytes.data(), 0x74, right);
        Put(bytes.data(), 0x200, std::array<std::int32_t, 4>{from, 0, to, 100});
        Put(bytes.data(), 0x89C, index);
    }
};

// Eight bytes a pixel, which the helpers of the bench do not do: pixels are counted in pairs of 32 bits.
std::vector<bench::Pixel> Numbered() {
    std::vector<bench::Pixel> words;
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x) words.insert(words.end(), {1000 + y * 100 + x, 5});
    return words;
}

D3D12_PLACED_SUBRESOURCE_FOOTPRINT Footprint(bench::Gpu& gpu, ID3D12Resource* texture, UINT64& total) {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    const auto desc = texture->GetDesc();
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
    return layout;
}

ComPtr<ID3D12Resource> Picture(bench::Gpu& gpu, const std::vector<bench::Pixel>& words) {
    auto texture = gpu.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, kWidth, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_COPY_DEST);
    UINT64 total = 0;
    const auto layout = Footprint(gpu, texture.Get(), total);
    auto upload = gpu.Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
    std::uint8_t* bytes = nullptr;
    bench::Must(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the upload maps");
    for (UINT y = 0; y < kHeight; ++y) std::memcpy(bytes + layout.Offset + y * layout.Footprint.RowPitch, &words[y * kWidth * 2], kWidth * 8);
    upload->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION to{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    from.PlacedFootprint = layout;
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Barrier(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kReads);
    gpu.Finish();
    return texture;
}

std::vector<bench::Pixel> Read(bench::Gpu& gpu, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
    UINT64 total = 0;
    const auto layout = Footprint(gpu, texture, total);
    auto readback = gpu.Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    to.PlacedFootprint = layout;
    gpu.Barrier(texture, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Barrier(texture, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    gpu.Finish();
    std::uint8_t* bytes = nullptr;
    bench::Must(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the readback maps");
    std::vector<bench::Pixel> words(kWidth * kHeight * 2);
    for (UINT y = 0; y < kHeight; ++y) std::memcpy(&words[y * kWidth * 2], bytes + layout.Offset + y * layout.Footprint.RowPitch, kWidth * 8);
    readback->Unmap(0, nullptr);
    return words;
}

// What the picture holds at the left edge: pixel x of the picture, or the number of the pixel it came from.
bool EdgeCame(const std::vector<bench::Pixel>& words, UINT from, UINT width) {
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x)
            if (words[(y * kWidth + x) * 2] != 1000 + y * 100 + (x < width ? from + x : x)) return false;
    return true;
}

}  // namespace

int main() {
    bench::Gpu gpu;
    live::Host host{};
    host.log = &Log;
    host.value = &Value;
    host.find = [](const char*, const char*) -> void* { ++g_finds; return nullptr; };
    const auto numbers = Numbered();
    const auto first = Picture(gpu, numbers), second = Picture(gpu, numbers);
    const Texture one(first.Get(), kWidth, kHeight), two(second.Get(), kWidth, kHeight), target(nullptr, kTarget, kHeight);
    std::vector<std::byte> context(0xE00);  // the game's rendering context: the list is at +0xD58
    Put(context.data(), 0xD58, static_cast<const void*>(gpu.list.Get()));
    // The simulator's eyes in a target of 128: the wide record covers 96 of them, the left eye the first 48. The pictures are 64
    // wide, so the record holds 48 of their pixels and the left eye reads 24.
    const float in = 0.9657f, out = 1.3764f;
    const View right(0, -(2 * in + out), out, 0, 96), left(1, -out, in, 0, 48), equal_right(0, -3, 1, 0, 96), equal_left(1, -1, 1, 0, 48);
    ds2::NoteWideEye(right.bytes.data(), 0);

    bench::BarrierSpy spy(gpu);
    {
        ds2::LeftEyeClouds clouds(host, context.data(), left.bytes.data(), target.get(), one.get(), two.get(), 0);
        std::vector<D3D12_RESOURCE_STATES> states;
        for (const auto& barrier : spy.seen)
            if (barrier.resource == first.Get() || barrier.resource == second.Get()) states.push_back(barrier.after);
        Check(states == std::vector<D3D12_RESOURCE_STATES>{D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE,
                  D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_DEST, kReads, kReads},
              "both cloud pictures are saved before either is overwritten");
        // What the pass would see: copy the pictures now, as the pass would read them.
        const auto probe = Picture(gpu, numbers);
        for (auto* picture : {first.Get(), second.Get()}) {
            gpu.Barrier(picture, kReads, D3D12_RESOURCE_STATE_COPY_SOURCE);
            gpu.Barrier(probe.Get(), kReads, D3D12_RESOURCE_STATE_COPY_DEST);
            gpu.list->CopyResource(probe.Get(), picture);
            gpu.Barrier(probe.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kReads);
            gpu.Barrier(picture, D3D12_RESOURCE_STATE_COPY_SOURCE, kReads);
            gpu.Finish();  // closes and runs the list that holds the band's move, and the copy
        }
        Check(true, "the call records on the list and the list runs");
        const auto seen = Read(gpu, probe.Get(), kReads);
        Check(EdgeCame(seen, 20, 24), "while the pass runs the left edge holds the band: 20 + 24 of the picture, as the lenses say");
        spy.seen.clear();
    }
    gpu.Finish();
    Check(spy.seen.size() == 4 && spy.seen[0].after == D3D12_RESOURCE_STATE_COPY_DEST &&
              spy.seen[1].after == D3D12_RESOURCE_STATE_COPY_DEST && spy.seen[2].after == kReads && spy.seen[3].after == kReads,
          "the two edges are restored in the same phase");
    Check(Read(gpu, first.Get(), kReads) == numbers && Read(gpu, second.Get(), kReads) == numbers, "and when it is over the pictures are as they were");
    Check(g_log.size() == 1 && g_log[0].find("band 20 + 24 of 64") != std::string::npos, "the band is said once");

    // The same eyes and no right eye before: the left eye changes nothing, and says why once.
    {
        ds2::LeftEyeClouds clouds(host, context.data(), left.bytes.data(), target.get(), one.get(), two.get(), 0);
    }
    {
        ds2::LeftEyeClouds clouds(host, context.data(), left.bytes.data(), target.get(), one.get(), two.get(), 0);
    }
    gpu.Finish();
    Check(Read(gpu, first.Get(), kReads) == numbers, "without the right eye's reach nothing moves");
    Check(g_log.size() == 2 && g_log[1].find("stay as the game has them") != std::string::npos, "it says so, once");

    // The fallback: a texture of 4 x 4 is no cloud picture.
    const auto tiny = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, D3D12_RESOURCE_FLAG_NONE, kReads);
    const Texture fallback(tiny.Get(), 4, 4);
    ds2::NoteWideEye(equal_right.bytes.data(), 0);
    {
        ds2::LeftEyeClouds clouds(host, context.data(), equal_left.bytes.data(), target.get(), fallback.get(), fallback.get(), 0);
    }
    gpu.Finish();
    Check(g_log.size() == 3 && g_log[2].find("not as seen: 4 x 4") != std::string::npos,
          "a fallback picture is refused, with its reason and its shape");

    // One picture for both arguments would be moved twice and put back twice, the second time over the first.
    ds2::NoteWideEye(right.bytes.data(), 0);
    {
        ds2::LeftEyeClouds clouds(host, context.data(), left.bytes.data(), target.get(), one.get(), one.get(), 0);
    }
    gpu.Finish();
    Check(Read(gpu, first.Get(), kReads) == numbers && g_log.size() == 4 && g_log[3].find("are one") != std::string::npos,
          "the same picture twice is refused");

    // Equal lenses: the left eye's own half is the right half of the record, pixel 24.
    ds2::NoteWideEye(equal_right.bytes.data(), 0);
    {
        ds2::LeftEyeClouds clouds(host, context.data(), equal_left.bytes.data(), target.get(), one.get(), two.get(), 0);
        const auto probe = Picture(gpu, numbers);
        gpu.Barrier(first.Get(), kReads, D3D12_RESOURCE_STATE_COPY_SOURCE);
        gpu.Barrier(probe.Get(), kReads, D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.list->CopyResource(probe.Get(), first.Get());
        gpu.Barrier(probe.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kReads);
        gpu.Barrier(first.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, kReads);
        gpu.Finish();
        Check(EdgeCame(Read(gpu, probe.Get(), kReads), 24, 24), "equal lenses: the band starts at pixel 24");
    }
    gpu.Finish();
    Check(Read(gpu, first.Get(), kReads) == numbers, "and the picture is whole again");
    // A skipped view can leave a wide record behind. Even the same parity is not the same frame.
    auto expect_no_move = [&](std::optional<std::uint32_t> a, std::optional<std::uint32_t> b, const char* why) {
        spy.seen.clear();
        ds2::NoteWideEye(right.bytes.data(), a);
        {
            ds2::LeftEyeClouds clouds(host, context.data(), left.bytes.data(), target.get(), one.get(), two.get(), b);
        }
        Check(spy.seen.empty(), why);
    };
    expect_no_move(42, 44, "a stale right eye never moves cloud pixels in a later frame");
    expect_no_move(42, {}, "an unreadable left frame keeps the original picture");
    expect_no_move({}, 42, "an unreadable right frame cannot authorize the left pass");
    expect_no_move({}, {}, "missing frame numbers do not establish a pair");
    const View smaller(1, -out, in, 0, 40);
    spy.seen.clear();
    ds2::NoteWideEye(right.bytes.data(), 0);
    {
        ds2::LeftEyeClouds clouds(host, context.data(), smaller.bytes.data(), target.get(), one.get(), two.get(), 0);
    }
    Check(spy.seen.empty(), "same frame with a different raster never borrows a cloud band");

    Check(!g_finds, "the render path never looks up a hook it already installed");
    return 0;
}
