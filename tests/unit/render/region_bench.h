// What the tests of the subtitles' pictures share: a software D3D12 device, pictures with a known pattern in, pixels out.
#pragma once

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace bench {

using Microsoft::WRL::ComPtr;

// A step that has to work for the rest to mean anything: it says something only when it does not. On 26 December three drawing tests failed once each while
// everything else ran beside them, and passed alone, without a word why: so what the computer has left to give goes with it.
inline void Must(bool ok, const char* what) {
    if (ok) return;
    MEMORYSTATUSEX left{sizeof left};
    GlobalMemoryStatusEx(&left);
    std::printf("FAIL: %s\n(the computer has %llu MB left to give, %lu percent of its memory is in use)\n", what, left.ullAvailPageFile >> 20, left.dwMemoryLoad);
    std::fflush(stdout);
    std::_Exit(1);
}

// What a test claims.
inline void Check(bool ok, const char* what) {
    if (ok) std::printf("ok: %s\n", what);
    Must(ok, what);
}

// The four bytes of a pixel as they lie in memory, the first in the lowest: red first for RGBA, blue first for BGRA.
using Pixel = std::uint32_t;
constexpr Pixel Bytes(unsigned first, unsigned second, unsigned third, unsigned alpha) {
    return first | (second << 8) | (third << 16) | (alpha << 24);
}
constexpr unsigned Channel(Pixel pixel, unsigned index) { return (pixel >> (8 * index)) & 0xff; }

struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;  // always open: what it holds runs at the next Finish
    ComPtr<ID3D12Fence> fence;
    UINT64 value = 0;

    Gpu() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> software;
        const D3D12_COMMAND_QUEUE_DESC description{};
        Must(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
                  SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
                  SUCCEEDED(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
                  SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
                  SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))) &&
                  SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))),
              "software D3D12");
    }

    // Until the queue has done everything that was submitted, by anybody.
    void Wait() {
        Must(SUCCEEDED(queue->Signal(fence.Get(), ++value)), "the card says when it is done");
        Must(SUCCEEDED(fence->SetEventOnCompletion(value, nullptr)), "somebody waits for the card");
        const auto done = fence->GetCompletedValue();
        if (done != value) std::printf("the card is at %llu of %llu, its reason %08lx\n", static_cast<unsigned long long>(done), static_cast<unsigned long long>(value),
                                       static_cast<unsigned long>(device->GetDeviceRemovedReason()));
        Must(done == value, "the card did all that it was given");  // (one that is gone is at the largest number)
    }

    // Runs what was recorded, waits for it, and opens the list again.
    void Finish() {
        ID3D12CommandList* lists[]{list.Get()};
        Must(SUCCEEDED(list->Close()), "the list closes");
        queue->ExecuteCommandLists(1, lists);
        Wait();
        Must(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)), "the list opens again");
    }

    ComPtr<ID3D12Resource> Make(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
        ComPtr<ID3D12Resource> made;
        const D3D12_HEAP_PROPERTIES heap{type};
        Must(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made))),
              "a resource");
        return made;
    }

    ComPtr<ID3D12Resource> Texture(DXGI_FORMAT format, UINT width, UINT height, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0},
                                       D3D12_TEXTURE_LAYOUT_UNKNOWN, flags};
        return Make(desc, D3D12_HEAP_TYPE_DEFAULT, state);
    }

    ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_STATES state) {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                       D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        return Make(desc, type, state);
    }

    void Barrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        if (from == to) return;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &barrier);
    }

    // A texture of four bytes a pixel that holds these, row by row, and is in `state` when this returns.
    ComPtr<ID3D12Resource> Picture(DXGI_FORMAT format, UINT width, const std::vector<Pixel>& pixels, D3D12_RESOURCE_STATES state,
                                   D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
        const auto height = static_cast<UINT>(pixels.size() / width);
        auto texture = Texture(format, width, height, flags, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT64 total = 0;
        const auto desc = texture->GetDesc();
        device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
        auto upload = Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
        std::uint8_t* bytes = nullptr;
        Must(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the upload buffer maps");
        for (UINT y = 0; y < height; ++y) std::memcpy(bytes + layout.Offset + y * layout.Footprint.RowPitch, &pixels[y * width], width * 4);
        upload->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        from.PlacedFootprint = layout;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Barrier(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, state);
        Finish();
        return texture;
    }

    // The pixels of a texture of four bytes a pixel that is in `state`, and is again afterwards. A picture that is wrong once in many runs is
    // worth more than the word FAIL: with DS2VR_KEEP_PICTURES=<folder> each one that is read lies there under its number (Raw's words), and a
    // later run of the same program compares its own with it. `odd` is 1 after one that differs, and stays 2 while it is made once more.
    std::vector<Pixel> Read(ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
        auto pixels = Raw(texture, state);
        if (odd != 2) odd = 0;
        if (kept.empty()) return pixels;
        const auto known = Load(Name("") + ".raw");
        std::size_t differ = 0;
        for (std::size_t i = 0; i < pixels.size() && !known.empty(); ++i) differ += i >= known.size() || pixels[i] != known[i];
        if (known.empty()) Save(Name("") + ".raw", pixels);
        if (odd == 2) std::printf("made once more, %zu words of picture %u differ\n", differ, reads);
        else if (differ) {
            odd = 1;
            const auto again = Raw(texture, state);
            std::printf("ODD: %zu words of picture %u are not those of an earlier run; read once more it is %s\n", differ, reads, again == pixels ? "the same" : again == known ? "right" : "another");
            Save(Name("wrong-picture"), pixels), Save(Name("wrong-again"), again);
            std::fflush(stdout);
        }
        ++reads;
        return pixels;
    }
    void Keep(const std::string& what, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) { Save(Name((odd == 1 ? "wrong-" : "right-") + what), Raw(texture, state)); }

    std::string kept = Folder();
    unsigned reads = 0;
    int odd = 0;

    static std::string Folder() {
        char name[MAX_PATH]{};
        const auto length = GetEnvironmentVariableA("DS2VR_KEEP_PICTURES", name, sizeof name);
        return length && length < sizeof name ? name : "";
    }
    // (what is odd has the process in its name: a later run must not write over it)
    std::string Name(const std::string& what) const {
        const auto number = kept + "/" + std::to_string(reads);
        return what.empty() ? number : number + "-" + std::to_string(GetCurrentProcessId()) + "-" + what + ".raw";
    }
    static void Save(const std::string& name, const std::vector<Pixel>& words) {
        std::FILE* file = nullptr;
        Must(!fopen_s(&file, name.c_str(), "wb") && std::fwrite(words.data(), 4, words.size(), file) == words.size() && !std::fclose(file), "a picture is kept");
    }
    static std::vector<Pixel> Load(const std::string& name) {
        std::FILE* file = nullptr;
        std::vector<Pixel> words;
        if (fopen_s(&file, name.c_str(), "rb")) return words;
        Pixel word = 0;
        while (std::fread(&word, 4, 1, file)) words.push_back(word);
        std::fclose(file);
        return words;
    }

    // What lies in a texture, in words of four bytes, row by row.
    std::vector<Pixel> Raw(ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
        const auto desc = texture->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT64 total = 0, row = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, &row, &total);
        auto readback = Buffer(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        to.PlacedFootprint = layout;
        Barrier(texture, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Barrier(texture, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
        Finish();
        std::uint8_t* bytes = nullptr;
        const auto mapped = readback->Map(0, nullptr, reinterpret_cast<void**>(&bytes));
        if (FAILED(mapped)) std::printf("no readback of %llu bytes: %08lx, the card's reason %08lx\n", total, static_cast<unsigned long>(mapped),
                                        static_cast<unsigned long>(device->GetDeviceRemovedReason()));
        Must(SUCCEEDED(mapped), "the readback maps");
        std::vector<Pixel> pixels(static_cast<std::size_t>(row / 4) * desc.Height);
        for (UINT y = 0; y < desc.Height; ++y) std::memcpy(&pixels[y * (row / 4)], bytes + layout.Offset + y * layout.Footprint.RowPitch, row);
        readback->Unmap(0, nullptr);
        return pixels;
    }
};

// Software D3D12 does not check the states of resources without the debug layer, which this machine does not have. So the
// transitions that every command list of the process records are written down here, as they are recorded, and a test
// follows what a resource went through. There is one at a time.
class BarrierSpy {
public:
    struct Seen {
        ID3D12Resource* resource;
        D3D12_RESOURCE_STATES before, after;
    };

    // All the lists of one kind share one table of functions, and the entry of ResourceBarrier is replaced in it. A barrier
    // of its own, recorded at the start, shows that the right entry was replaced.
    explicit BarrierSpy(Gpu& gpu, D3D12_COMMAND_LIST_TYPE kind = D3D12_COMMAND_LIST_TYPE_DIRECT) {
        Must(!active_, "one spy at a time");
        ComPtr<ID3D12CommandAllocator> memory;
        ComPtr<ID3D12GraphicsCommandList> list = gpu.list;
        const bool other = kind != D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (other) Must(SUCCEEDED(gpu.device->CreateCommandAllocator(kind, IID_PPV_ARGS(&memory))) &&
                        SUCCEEDED(gpu.device->CreateCommandList(0, kind, memory.Get(), nullptr, IID_PPV_ARGS(list.ReleaseAndGetAddressOf()))), "a list of that kind");
        table_ = *reinterpret_cast<void***>(list.Get());
        real_ = reinterpret_cast<Barrier>(table_[kResourceBarrier]);
        DWORD was = 0;
        Must(VirtualProtect(&table_[kResourceBarrier], sizeof(void*), PAGE_READWRITE, &was), "the table can be written");
        table_[kResourceBarrier] = reinterpret_cast<void*>(&Record);
        active_ = this;
        const auto probe = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_RESOURCE_BARRIER turn{};
        turn.Transition = {probe.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &turn);
        Must(seen.size() == 1 && seen[0].resource == probe.Get(), "the spy sees a barrier");
        std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
        list->ResourceBarrier(1, &turn);
        if (other) list->Close();  // (never run)
        gpu.Finish();
        seen.clear();
    }
    ~BarrierSpy() {
        table_[kResourceBarrier] = reinterpret_cast<void*>(real_);
        active_ = nullptr;
    }
    BarrierSpy(const BarrierSpy&) = delete;
    BarrierSpy& operator=(const BarrierSpy&) = delete;

    std::vector<Seen> seen;
    std::function<void()> at_barrier;

    // Whether the transitions of the resource, from the first to the last, each leave it where the next takes it from.
    // `left` is where the last one leaves it, or `from` when there is none.
    bool Follows(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES& left) const {
        left = from;
        for (const auto& one : seen) {
            if (one.resource != resource) continue;
            if (one.before != left) return false;
            left = one.after;
        }
        return true;
    }
    // Whether a compute list may name every state, and each texture goes on from the state that it was left in. (A card's driver says nothing
    // when a list does otherwise, and may then do anything.) A texture that a list leaves in COMMON is no longer in it once that list has read
    // it, so it may not go on from there: the card would not wait for what still reads it.
    bool FitCompute() const {
        constexpr auto allowed = D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_DEST |
                                 D3D12_RESOURCE_STATE_COPY_SOURCE;
        for (std::size_t i = 0; i < seen.size(); ++i) {
            if ((seen[i].before | seen[i].after) & ~allowed) return false;
            for (std::size_t next = i + 1; next < seen.size(); ++next) {
                if (seen[next].resource != seen[i].resource) continue;
                if (seen[next].before != seen[i].after || seen[i].after == D3D12_RESOURCE_STATE_COMMON) return false;
                break;
            }
        }
        return !seen.empty();
    }
    unsigned Count(ID3D12Resource* resource) const {
        unsigned count = 0;
        for (const auto& one : seen) count += one.resource == resource;
        return count;
    }

private:
    using Barrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);
    static constexpr std::size_t kResourceBarrier = 26;  // counting from QueryInterface, after SetPipelineState

    static void STDMETHODCALLTYPE Record(ID3D12GraphicsCommandList* list, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
        for (UINT i = 0; i < count; ++i) {
            if (barriers[i].Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) continue;
            const auto& t = barriers[i].Transition;
            active_->seen.push_back({t.pResource, t.StateBefore, t.StateAfter});
        }
        if (active_->at_barrier) active_->at_barrier();
        active_->real_(list, count, barriers);
    }
    inline static BarrierSpy* active_ = nullptr;
    void** table_ = nullptr;
    Barrier real_ = nullptr;
};

}  // namespace bench
