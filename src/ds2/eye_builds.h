// With the option of one eye: makes each picture of the game a whole pair on its way to the headset, on the queue that shows it.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>

#include "core/live.h"
#include "ds2/limb_check.h"
#include "ds2/pair_guides.h"
#include "render/eye_build.h"
#include "render/frame_ring.h"

namespace ds2 {

class EyeBuilds {
public:
    using Log = std::function<void(const std::string&)>;
    // On the thread that shows the picture, for a pair of the game: what FrameRing::Push records in place of the copy.
    render::FrameRing::Fill For(const live::Presented& picture, std::uint64_t draw, const Log& log);
    // Start only the fixed buffers. The renderer must still send both eyes until the full picture fits.
    void Warm(const live::Presented& picture, const Log& log);
    // On the same thread, for a pair of a form that draws both eyes: lets go of what the other form needs. Never waits.
    void Rest();
    void Forget();  // the session ends. What the card still reads is held by the ring
    // For the report, from any thread.
    std::uint64_t made() const { return made_; }
    std::uint64_t skipped() const { return skipped_; }
    unsigned card_us() const { return card_us_; }

private:
    struct Making {
        std::shared_ptr<render::EyeBuild> build;
        std::string why;
    };
    bool Prepare(const live::Presented& picture, const Log& log);
    void Drop();
    bool Make(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, ID3D12Resource* picture, render::FrameRing::Held& held, std::uint64_t draw,
              const Log& log);

    std::shared_ptr<render::EyeBuild> build_;
    std::shared_ptr<LimbCheck> limbs_ = std::make_shared<LimbCheck>();
    std::future<Making> making_;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;  // of the pictures that `build_` takes, or the one being made will
    UINT width_ = 0, height_ = 0;
    std::uint64_t request_ = 0;  // the choice for which the maker was started
    bool refused_ = false, told_ = false, warming_ = false;
    // Two that are shown, those that the card still makes, and the last ones that the guides keep.
    std::array<std::shared_ptr<PairGuide>, 12> pairs_;
    // With a larger DLSS: what the made eye of each of those got of it, and what the game's last picture of each eye had, left first.
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 12> lent_;
    std::array<std::shared_ptr<const PairGuide>, 2> last_;
    unsigned unlent_ = 0;  // pairs since one had such detail
    std::atomic<std::uint64_t> made_ = 0, skipped_ = 0;
    std::atomic<unsigned> card_us_ = 0;
};

}  // namespace ds2
