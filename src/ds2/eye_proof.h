#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "ds2/eye_proof_identity.h"
#include "render/sbs_copy.h"

struct ID3D12Resource;
struct ID3D12GraphicsCommandList;
struct ID3D12CommandQueue;
namespace render { struct RingPicture; }
namespace xr { struct DrawnEyes; }

namespace ds2 {

// One private, opt-in burst of exactly three fresh projections.
class EyeProof {
public:
    EyeProof();
    ~EyeProof();
    std::uint64_t ticket() const { return active_.load(std::memory_order_relaxed); }
    std::string Command(std::string_view words, bool ready, const std::filesystem::path& folder);
    void Record(std::uint64_t ticket, ID3D12GraphicsCommandList& list, ID3D12CommandQueue& queue,
                const render::RingPicture& source, ID3D12Resource& image, DXGI_FORMAT destination,
                const render::SbsCopy& copy, const EyeProofIdentity& identity, const xr::DrawnEyes& eyes);
    void Finish(std::uint64_t ticket, bool projected);
    void Invalidate();

private:
    struct Burst;
    std::mutex lock_;
    std::unique_ptr<Burst> burst_;
    std::atomic<std::uint64_t> active_ = 0;
    std::uint64_t next_ = 0;
};

}  // namespace ds2
