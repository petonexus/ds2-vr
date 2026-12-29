// What the game gives DLSS for each pair, kept for the frames the mod makes between two of them.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "decima/sky_motion.h"
#include "render/eye_build.h"
#include "render/eye_stops.h"
#include "render/middle_pictures.h"
#include "render/sky_motion.h"

namespace ds2 {

struct PairGuide {
    render::PairMotion motion;
    render::PairMiddle middle;
    std::uint64_t draw = 0;    // NativeDraw::id, which the pair's picture carries too
    std::uint32_t serial = 0;  // the game's own count of frames: the motion comes from the one before
    std::array<decima::sky::Transfer::View, 2> views{};
    std::array<render::Stand, 2> stands{};  // of the eyes over the ground, for MarkPlants
    std::array<std::array<float, 12>, 2> camera{};  // render::WarpEye::camera
    std::optional<render::BuildFrame> turn;  // with the option of one eye: how both eyes saw, and which of them were drawn
};

class PairGuides {
public:
    // Two that are shown, those whose pictures the card still draws, and the one being written.
    static constexpr std::size_t kPlaces = 7;
    void Want(bool on) { told_ = false, wanted_ = on; }  // from any thread
    bool wanted() const { return wanted_; }
    // The headset's images can show a denser middle, or why that is not to be tried (again) in this session.
    void WantMiddle(bool on, std::string_view why = {});
    bool middle_wanted() const { return wanted_ && middle_wanted_; }
    bool middle_refused() const { return wanted_ && told_ && !middle_wanted_; }  // this session makes none, or none any more
    void RestMiddle(std::string_view why);  // it stays wanted, but the pairs that come now have none

    // The render thread, right before SkyMotion, which writes there. Null when a reader holds every place, and nothing is kept then.
    // `single`: of a pair with one eye, which may be wider than its tile.
    const render::PairMotion* Place(ID3D12Resource* vectors, render::EyePlace right, std::uint64_t draw, bool single = false);
    // Right after it, once it has written there. `feet`: how high the player's stand in the world (feet_height.h).
    void Keep(const decima::sky::Transfer& way, std::uint64_t draw, const std::optional<render::BuildFrame>& turn = {}, std::optional<double> feet = {});
    // Later in the same list, once DLSS made both eyes and their middles: what the middles got, for the same draw.
    bool KeepMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, ID3D12Resource* picture, D3D12_RESOURCE_STATES state,
                    const std::array<render::MiddleOutput, 2>& eyes, std::uint64_t draw, std::string& why);
    // The same when DLSS made the whole of each eye larger: what that saw more (render/eye_stops.h). `made`: what middle() says then.
    // `more`: the other eye of the same draw came before and stays. A failure is told and no more: today's middles may still be made.
    bool KeepStops(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, ID3D12Resource* picture, D3D12_RESOURCE_STATES state,
                   const std::array<render::MiddleOutput, 2>& eyes, std::uint64_t draw, std::string_view made, std::string& why, bool more = false);
    // What was kept for this draw, or null. The card has written it once it has finished the picture of the same draw. A
    // reader holds it until the card has read it. Only the headset, after the ring's copy has finished, says
    // arrived. Looking up a guide for any other reason must not shorten the history of pictures still in flight.
    std::shared_ptr<const PairGuide> Find(std::uint64_t draw, bool arrived = false);
    // With the option of one eye, on the thread that shows the picture: what the game wrote for this draw, and what is found for it from
    // then on, which has both eyes.
    std::shared_ptr<const PairGuide> Written(std::uint64_t draw) const;
    void Complete(std::shared_ptr<const PairGuide> pair);
    void Hurry(bool on) { hurry_ = on; }  // the card is short of room: textures of a form that is not used now go as soon as the card allows
    bool holds_middles() const { return holds_middles_; }  // textures of today's middles are there
    std::string middle() const;  // "made", "not yet", or why the middle of the eyes stays as it was
    std::uint64_t kept() const { return kept_; }
    std::uint64_t refused() const { return refused_; }
    // Once nothing calls Keep any more. The game's own texture keeps alive what the card may still be writing.
    void Forget();

private:
    // The card is never this many pairs behind the game.
    static constexpr std::uint64_t kSettled = 16;
    static constexpr std::uint64_t kFound = 4;     // pairs: whoever looks for an older one is too late
    static constexpr std::uint64_t kUnused = 300, kSoon = 8;  // pairs after the last with a middle, or with stops. Then their textures go. The second: in a hurry
    struct Replaced {
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> textures;
        std::uint64_t draw = 0;
    };

    void Name(ID3D12Resource* vectors, std::size_t place, bool clear_old = false);
    void Retired(std::size_t place) { retired_[place] = ++revision_; }
    void ClearOldNames(ID3D12Resource* vectors, std::size_t writing);

    mutable std::mutex lock_;
    std::array<std::shared_ptr<PairGuide>, kPlaces> places_;
    struct LastUse {
        bool fits_both = false, arrived = false;
    };
    std::array<LastUse, kPlaces> last_{};
    std::array<std::uint64_t, 2> shapes_{};  // last pair needing both views, last needing only one
    std::array<std::uint64_t, kPlaces> retired_{};
    std::uint64_t revision_ = 0;
    std::size_t next_ = kPlaces;  // where Place let SkyMotion write
    std::vector<Replaced> replaced_;
    std::deque<std::shared_ptr<const PairGuide>> complete_;
    std::uint64_t stops_ = 0, middles_ = 0;  // the last draw that had some
    std::string middle_;
    std::atomic<bool> wanted_ = false, middle_wanted_ = false, told_ = false, hurry_ = false, holds_middles_ = false;
    std::atomic<std::uint64_t> kept_ = 0, refused_ = 0;
};

PairGuides& GamePairGuides();

}  // namespace ds2
