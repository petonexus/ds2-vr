#include "ds2/eye_proof.h"

#include <objbase.h>

#include <algorithm>
#include <array>
#include <fstream>

#include "core/json.h"
#include "render/frame_ring.h"
#include "xr/session.h"

namespace ds2 {
namespace {
using Microsoft::WRL::ComPtr;

constexpr std::size_t kPictures = 3;
constexpr UINT64 kMaximumBytes = 32ull * 1024 * 1024;
// D3D12 private-data key that keeps the readback fence alive with its buffer.
constexpr GUID kFenceOfReadback{0x9d21dd41, 0x65f0, 0x4ce8,
    {0x8b, 0x82, 0x6c, 0x73,
     0xf0, 0x36, 0x45, 0x9b}};

std::string Reply(const char* why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

UINT PixelBytes(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM: return 4;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    default: return 0;
    }
}

std::string Numbers(auto... items) {
    std::string json;
    ((json += (json.empty() ? "" : ",") + std::to_string(items)), ...);
    return "[" + json + "]";
}

std::string Lenses(const xr::DrawnEyes& eyes) {
    std::string result = "[";
    for (std::size_t i = 0; i < eyes.fov.size(); ++i) {
        const auto& a = eyes.fov[i];
        const auto& p = (*eyes.poses)[i];
        if (i) result += ',';
        result += core::Json().Raw("fov", Numbers(a.angleLeft, a.angleRight, a.angleDown, a.angleUp))
            .Raw("position", Numbers(p.position.x, p.position.y, p.position.z))
            .Raw("orientation", Numbers(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w)).Text();
    }
    return result + "]";
}

void State(ID3D12GraphicsCommandList& list, ID3D12Resource& image, UINT slice,
           D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {&image, slice, from, to};
    list.ResourceBarrier(1, &barrier);
}

struct Sample {
    EyeProofIdentity identity;
    render::SbsCopy copy;
    xr::DrawnEyes eyes;
    std::uint64_t estimated_draw = 0;
    DXGI_FORMAT target = DXGI_FORMAT_UNKNOWN;
    ComPtr<ID3D12Resource> buffer;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, 4> planes;
    GUID retention{};
    UINT64 bytes = 0;
    UINT top = 0, height = 0, border_x = 0, border_y = 0;
    bool retained = false, recorded = false, fenced = false;

    ~Sample() {
        // A timeout or failed Signal does not authorize releasing a buffer referenced by queued commands.
        if (retained && Reclaimable()) queue->SetPrivateData(retention, 0, nullptr);
    }
    bool Reclaimable() const {
        return !recorded || (fence && (fence->GetCompletedValue() == UINT64_MAX ||
                                      (fenced && fence->GetCompletedValue() >= 1)));
    }
    bool ready() const { return fenced && fence->GetCompletedValue() == 1; }
    bool Prepare(ID3D12Resource& input, ID3D12Resource& output, ID3D12CommandQueue& owner) {
        const auto before = input.GetDesc(), after = output.GetDesc();
        const auto pixel_format = [](D3D12_RESOURCE_DESC desc, UINT slices, UINT width, UINT rows) {
            return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.SampleDesc.Count == 1 &&
                   desc.DepthOrArraySize == slices && desc.MipLevels == 1 && desc.Width == width &&
                   desc.Height == rows && PixelBytes(desc.Format) != 0;
        };
        if (after.Width < copy.width || after.Height < copy.height) return false;
        border_x = (static_cast<UINT>(after.Width) - copy.width) / 2;
        border_y = (after.Height - copy.height) / 2;
        if (!copy.PixelMatched() || copy.width > 4096 || copy.height < 32 || copy.height > 4096 ||
            !pixel_format(before, 1, 2 * copy.width, copy.height) || !pixel_format(after, 2, copy.width + 2 * border_x, copy.height + 2 * border_y) ||
            PixelBytes(target) != PixelBytes(after.Format) || owner.GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
            return false;
        top = copy.height * 42 / 100;
        height = copy.height * 69 / 100 - top;
        ComPtr<ID3D12Device> device;
        if (FAILED(owner.GetDevice(IID_PPV_ARGS(&device)))) return false;
        for (std::size_t i = 0; i < planes.size(); ++i) {
            auto tile = i < 2 ? before : after;
            tile.Width = copy.width;
            tile.Height = height;
            tile.DepthOrArraySize = 1;
            const UINT64 offset = (bytes + 511) & ~UINT64{511};
            UINT64 extent = 0;
            device->GetCopyableFootprints(&tile, 0, 1, offset, &planes[i], nullptr, nullptr, &extent);
            // The offset in the footprint is relative to the start of our buffer. Reserve all rows.
            bytes = planes[i].Offset + UINT64{planes[i].Footprint.RowPitch} * height;
            if (!extent || planes[i].Offset != offset || bytes > kMaximumBytes) return false;
        }
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
            {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        queue = &owner;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                  nullptr, IID_PPV_ARGS(&buffer))) ||
            FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) ||
            FAILED(CoCreateGuid(&retention)) || FAILED(buffer->SetPrivateDataInterface(kFenceOfReadback, fence.Get())))
            return false;
        retained = SUCCEEDED(queue->SetPrivateDataInterface(retention, buffer.Get()));
        return retained;
    }
    void Copy(ID3D12GraphicsCommandList& list, ID3D12Resource& input, ID3D12Resource& output) {
        const auto copy_plane = [&](UINT to, ID3D12Resource& image, UINT slice, UINT x, UINT y) {
            D3D12_TEXTURE_COPY_LOCATION from{&image, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            from.SubresourceIndex = slice;
            D3D12_TEXTURE_COPY_LOCATION into{buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            into.PlacedFootprint = planes[to];
            const D3D12_BOX crop{x, y + top, 0, x + copy.width, y + top + height, 1};
            list.CopyTextureRegion(&into, 0, 0, 0, &from, &crop);
        };
        recorded = true;
        State(list, input, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        for (UINT eye = 0; eye < 2; ++eye) copy_plane(eye, input, 0, eye * copy.width, 0);
        State(list, input, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        for (UINT eye = 0; eye < 2; ++eye) {
            State(list, output, eye, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy_plane(2 + eye, output, eye, border_x, border_y);
            State(list, output, eye, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
    }
    bool Save(const std::filesystem::path& file) const {
        const D3D12_RANGE read{0, static_cast<SIZE_T>(bytes)}, nothing{};
        void* mapped = nullptr;
        if (!ready() || FAILED(buffer->Map(0, &read, &mapped))) return false;
        std::ofstream out(file, std::ios::binary);
        for (const auto& plane : planes) {
            const auto* start = static_cast<const char*>(mapped) + plane.Offset;
            const auto w = static_cast<std::streamsize>(copy.width) * PixelBytes(plane.Footprint.Format);
            for (UINT row = 0; row < height && out; ++row)
                out.write(start + UINT64{row} * plane.Footprint.RowPitch, w);
        }
        buffer->Unmap(0, &nothing);
        out.close();
        return out.good();
    }
    std::string Metadata(std::string_view file) const {
        return core::Json().Add("file", file).Add("id", identity.id).Add("publication", identity.publication)
            .Add("estimated_draw", estimated_draw).Add("serial", identity.serial).Add("lease", identity.lease)
            .Add("epoch", identity.epoch).Add("source_display", identity.source_display).Add("display", identity.display)
            .Add("present", identity.present).Raw("eyes", Lenses(eyes)).Raw("extent", Numbers(copy.width, copy.height))
            .Raw("crop", Numbers(0, top, copy.width, height)).Add("source_format", static_cast<unsigned>(copy.source.view_format))
            .Add("target_format", static_cast<unsigned>(target)).Add("decode", static_cast<unsigned>(copy.source.decode))
            .Add("detail", copy.detail_percent).Text();
    }
};
}  // namespace

struct EyeProof::Burst {
    std::array<std::unique_ptr<Sample>, kPictures> samples;
    std::uint64_t id = 0, until = 0;
    std::size_t count = 0;
    const char* issue = nullptr;
    bool pending = false;
};

EyeProof::EyeProof() = default;
EyeProof::~EyeProof() = default;

std::string EyeProof::Command(std::string_view words, bool ready, const std::filesystem::path& folder) {
    std::unique_lock lock(lock_);
    if (words == "arm") {
        if (!ready || folder.empty()) return Reply("the proof needs stable stereo and a private log folder");
        if (burst_) return Reply("finish or cancel the preceding proof first");
        burst_ = std::make_unique<Burst>();
        burst_->id = ++next_;
        burst_->until = GetTickCount64() + 4000;
        active_ = burst_->id;
        return core::Json().Add("ok", true).Add("run", burst_->id).Text();
    }
    if (!burst_) return Reply("there is no eye copy proof");
    auto& b = *burst_;
    if (ticket() && GetTickCount64() > b.until) {
        active_ = 0;
        b.issue = "the consecutive capture did not finish";
    }
    if (words == "cancel") {
        active_ = 0;
        b.issue = "cancelled";
        if (b.pending || std::ranges::any_of(b.samples, [](const auto& s) { return s && !s->Reclaimable(); }))
            return Reply("wait for the in-flight capture to finish");
        burst_.reset();
        return core::Json().Add("ok", true).Text();
    }
    if (b.issue) return Reply(b.issue);
    const bool complete = b.count == kPictures && !b.pending &&
                          std::ranges::all_of(b.samples, [](const auto& s) { return s && s->ready(); });
    if (words == "status")
        return core::Json().Add("ok", true).Add("run", b.id).Add("pictures", b.count).Add("ready", complete).Text();
    if (words != "save" || !complete) return Reply("wait for the private capture to retire before saving");
    auto finished = std::move(burst_);
    lock.unlock();
    const auto path = folder / ("eye-proof-" + std::to_string(GetCurrentProcessId()) + "-" +
                                std::to_string(GetTickCount64()) + "-" + std::to_string(finished->id));
    std::error_code error;
    if (!std::filesystem::create_directory(path, error)) return Reply("cannot reserve the private capture directory");
    std::string frames = "[";
    for (const auto& sample : finished->samples) {
        const auto name = std::to_string(sample->identity.id) + ".raw";
        if (!sample->Save(path / name)) return Reply("a private plane did not save");
        if (frames.size() > 1) frames += ',';
        frames += sample->Metadata(name);
    }
    std::ofstream metadata(path / "capture.json", std::ios::binary);
    metadata << core::Json().Add("schema", 1).Add("run", finished->id).Add("pid", GetCurrentProcessId())
        .Add("stage", "same_list_eye_copy").Raw("frames", frames + "]").Text();
    metadata.close();
    if (!metadata) return Reply("private metadata did not save");
    const auto utf8 = path.u8string();
    return core::Json().Add("ok", true).Add("run", finished->id)
        .Add("folder", std::string_view(reinterpret_cast<const char*>(utf8.data()), utf8.size())).Text();
}

void EyeProof::Record(std::uint64_t id, ID3D12GraphicsCommandList& list, ID3D12CommandQueue& queue,
                      const render::RingPicture& source, ID3D12Resource& image, DXGI_FORMAT destination,
                      const render::SbsCopy& copy, const EyeProofIdentity& identity, const xr::DrawnEyes& eyes) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || !id || id != ticket() || !burst_ || burst_->pending) return;
    auto& b = *burst_;
    const auto fail = [&](const char* issue) { b.issue = issue; active_ = 0; };
    if (GetTickCount64() > b.until) return fail("the consecutive capture did not finish");
    if (!identity.Valid() || !eyes.poses || source.flat || !source.texture) return fail("the picture has no tracked stereo pose");
    if (b.count) {
        const auto& last = *b.samples[b.count - 1];
        if (!identity.Follows(last.identity) || copy.width != last.copy.width || copy.height != last.copy.height ||
            copy.source.view_format != last.copy.source.view_format || copy.source.decode != last.copy.source.decode ||
            copy.detail_percent != last.copy.detail_percent || destination != last.target || &queue != last.queue.Get())
            return fail("a picture, tracking epoch, or copy profile changed within the burst");
    }
    auto sample = std::make_unique<Sample>();
    sample->identity = identity;
    sample->copy = copy;
    sample->eyes = eyes;
    sample->estimated_draw = source.head.draw_id;
    sample->target = destination;
    if (!sample->Prepare(*source.texture.Get(), image, queue)) return fail("unsupported eye copy layout or capture budget");
    sample->Copy(list, *source.texture.Get(), image);
    b.samples[b.count] = std::move(sample);
    b.pending = true;
}

void EyeProof::Finish(std::uint64_t id, bool projected) {
    const std::lock_guard lock(lock_);
    if (!burst_ || burst_->id != id || !burst_->pending) return;
    auto& b = *burst_;
    auto& sample = *b.samples[b.count];
    sample.fenced = SUCCEEDED(sample.queue->Signal(sample.fence.Get(), 1));
    b.pending = false;
    if (!sample.fenced || !projected) b.issue = "the capture list or frame submission failed";
    if (b.issue || ++b.count == kPictures) active_ = 0;
}

void EyeProof::Invalidate() {
    const std::lock_guard lock(lock_);
    if (ticket()) {
        active_ = 0;
        burst_->issue = "stereo session or dimensions changed during the capture";
    }
}

}  // namespace ds2
