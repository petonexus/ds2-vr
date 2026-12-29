// The experimental mode in which the mod itself makes the frames between two pairs of the game, on a queue of its own.
// The headset then has something new for every refresh, however long the game's own work on the card is.
#pragma once

#include <d3d12.h>
#include <openxr/openxr.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/menu_switch.h"
#include "core/even_turn.h"
#include "core/made_frame.h"
#include "core/magazines.h"
#include "core/pair_playout.h"
#include "ds2/pair_guides.h"
#include "render/frame_ring.h"
#include "render/frame_warp.h"
#include "render/gpu_work.h"
#include "render/region_ring.h"
#include "render/sbs_blit.h"

namespace ds2 {

struct OwnFrameCounts {
    std::atomic<std::uint64_t> made = 0, plain = 0;                  // refreshes with a made picture, and with a pair's own
    std::atomic<std::uint64_t> beyond = 0;                            // of the made ones: on past the newest pair, since the next was late
    std::atomic<std::uint64_t> stood = 0;                             // and of them: the same as the refresh before, for a pair later still
    std::atomic<std::uint64_t> no_head = 0, no_motion = 0, gaps = 0;  // pairs that nothing could lead to
    std::atomic<std::uint64_t> middles = 0;                           // refreshes with the dense middle of the eyes
    std::atomic<unsigned> card_us = 0;                               // of the last made picture that the card finished
    std::atomic<unsigned> list_us = 0;                               // the least that a whole refresh took on the card in the last second
    std::atomic<unsigned> lead_ms = 0;                               // OwnFrames::lead
    void Reset() { made = plain = beyond = stood = no_head = no_motion = gaps = middles = 0, card_us = list_us = lead_ms = 0; }
};

class OwnFrames {
public:
    // Where the head was for a pair, and what each eye saw.
    struct Head {
        std::array<XrPosef, 2> poses;
        std::array<XrFovf, 2> fov;
        std::uint64_t epoch = 0;
        XrTime display = 0;  // the time that the head was asked for
        core::Magazines magazines{};  // in the hands of that pair
        std::optional<float> heading;  // of the player, while the stick turns him smoothly
        core::Grips grips{};           // where he held the controllers
        core::Quat look{};             // as he looked then: `poses` look to where he will by the time that the pair is seen (xr/head_lead.h)
        std::array<bool, 2> carries{};  // the hands with cargo in them
    };
    using FindHead = std::function<std::optional<Head>(const render::RingPicture&)>;

    static bool Asked();        // by the launcher. The mod then holds the pace of the pairs too, in place of NVIDIA Reflex
    static bool MiddleAsked();  // the denser middle of each eye comes with them, unless a trial leaves it out: DS2VR_OWN_MIDDLE=0

    using Log = std::function<void(const std::string&)>;

    static std::unique_ptr<OwnFrames> Open(ID3D12Device* device, OwnFrameCounts& counts, Log log, std::string& error);
    ~OwnFrames();
    OwnFrames(const OwnFrames&) = delete;
    OwnFrames& operator=(const OwnFrames&) = delete;

    ID3D12CommandQueue* queue() const { return queue_.Get(); }

    // The picture whose turn it is: of a pair, the one that the frames now go towards, which may leave a newer one waiting for a
    // refresh. Anything else as soon as the card has finished it. Each is noted in its order. Never waits.
    std::shared_ptr<const render::RingPicture> Newest(const render::FrameRing& ring, const FindHead& find);
    // The same for a part of the interface. `held` stays until the next one is finished.
    render::RegionNewest Newest(const render::RegionRing& ring, std::size_t part, const render::RegionNewest& held);

    // How far between the last two of them the refresh being made stands, or none for the picture as it is.
    std::optional<float> Between(const render::RingPicture& shown) const;
    // Where the headset has the eyes at the refresh being made, before what follows is asked. None: it does not know, or the picture stays
    // where it was drawn.
    void Look(const std::array<XrPosef, 2>& eyes, bool known) { look_ = known ? std::optional(eyes) : std::nullopt; }
    static inline core::MenuSwitch place{true};  // "set own.place 1": every picture goes along with the way of the head
    static inline core::MenuSwitch hands{true};  // "set own.hands 1": what turns with a hand goes the hand's way from pair to pair, not straight
    static inline const std::atomic<double>* past_late = nullptr;  // "set own.past_late 0": nothing goes on past the newest pair, when the next is late
    // Where the mod's own magazines belong in a picture made at `part`: the gloves in it are on their way too.
    core::Magazines MagazinesAt(float part) const;
    std::optional<float> HeadingAt(float part) const;
    // From where the eyes see that picture, on the way of the head since then too. `drawn`: the eyes of the newest pair, whose look it keeps.
    std::array<XrPosef, 2> EyesAt(float part, std::array<XrPosef, 2> drawn) const;
    // The heading in the picture that this refresh shows, and the refresh that the stick had turned him to it for. None: his turns snap.
    std::optional<core::EvenTurn::Moment> Turned(std::optional<float> part) const;
    // Inside the list that draws the eyes. Null: draw the picture as it is.
    const render::SbsSource* Record(ID3D12GraphicsCommandList* list, const render::SbsBlit& blit, std::optional<float> part, render::DenseEyes* dense = nullptr);
    // The same before that list, on a compute queue: the card then works at it beside the game's drawing, not in turns with it. `draws` is what
    // the list goes to, and waits for this on the card. None: not asked for, or the card cannot.
    std::optional<const render::SbsSource*> Ahead(render::GpuWork& draws, const render::SbsBlit& blit, std::optional<float> part, render::DenseEyes* dense);
    static inline core::MenuSwitch beside{false};  // "set own.beside 1"
    // After Record in the same list: what the dense middles add to the picture that is drawn. Null: nothing.
    const render::MiddleDetail* detail(const render::RingPicture& shown) const {
        return made_now_ ? detail_made_ : &shown == newest_.picture.get() ? detail_newest_ : nullptr;
    }

    // Every refresh, once it is over: what it shows, when it is seen and how long it lasts, in nanoseconds. 0: it was not drawn.
    void Seen(const render::RingPicture* shown, std::int64_t display, std::int64_t refresh);
    // After everything of this refresh was submitted: what the card may still read stays. `shown`: what this refresh drew, which
    // during a fade is older than the newest.
    void Submitted(const render::GpuWork& gpu, std::shared_ptr<const render::RingPicture> shown,
                   const std::array<render::RegionNewest, 4>& parts);

    // Seconds from the time a head is asked for to the middle of the refreshes that show its pair: the camera looks that far ahead.
    float lead() const { return static_cast<float>(lead_.seconds()); }
    // Three seconds of pairs without one made picture: the game need not keep the pace that leaves room for them.
    bool idle() const { return refused_ || unhelped_ > 90; }
    bool held_generation() const { return kept_; }

private:
    struct Pair {
        std::shared_ptr<const render::RingPicture> picture;
        std::shared_ptr<const PairGuide> guide;
        std::optional<Head> head;
    };
    struct Motion {
        std::shared_ptr<const PairGuide> guide;
        render::WarpEyes eyes;
    };
    struct Held {
        UINT64 list = 0;
        std::vector<std::shared_ptr<const void>> what;
    };

    struct Kind {
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        DXGI_COLOR_SPACE_TYPE color{};
        UINT width = 0, height = 0;
        bool operator==(const Kind&) const = default;
    };
    static Kind KindOf(const render::RingPicture& picture);

    OwnFrames(OwnFrameCounts& counts, Log log) : counts_(counts), log_(std::move(log)) {}
    const render::SbsSource* Refuse(const std::string& why);
    void LetGoWarp();
    void Beside(bool on);
    static bool GoesAlong();  // see place
    std::array<core::Vec3, 3> GoneOn(float part) const;  // each eye, then his neck
    const render::MiddleDetail* DetailOf(ID3D12GraphicsCommandList* list, render::DenseEyes& dense, const Pair& pair, const Pair& other);
    void Arrived(std::shared_ptr<const render::RingPicture> picture, std::optional<Head> head);

    OwnFrameCounts& counts_;
    const Log log_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    std::deque<std::shared_ptr<const render::RingPicture>> waiting_;   // for the card
    std::deque<std::shared_ptr<const render::RingPicture>> finished_;  // for their turn
    std::array<render::RegionNewest, 4> parts_;
    std::uint64_t seen_ = 0;
    Pair before_, newest_;
    unsigned joined_ = 0;    // pairs in a row that each lead to the next
    bool snapped_ = false;   // the newest of them came with a snap turn
    unsigned unhelped_ = 0;  // pairs since a picture was made
    core::PairPlayout playout_;
    core::ShownAge lead_;
    double display_ = 0, refresh_ = 0;  // of the last refresh, in seconds
    std::optional<std::array<XrPosef, 2>> look_;
    std::vector<Motion> motions_;  // not yet given to the card
    std::unique_ptr<render::FrameWarp> warp_;
    struct Making {
        std::unique_ptr<render::FrameWarp> warp;
        std::string why;
    };
    std::future<Making> making_;
    Kind kind_;  // of the pictures that `warp_` takes, or the one being made will
    std::unique_ptr<render::SbsSource> made_;
    std::vector<std::shared_ptr<const void>> read_;  // by the list being recorded
    std::deque<Held> held_;
    const render::MiddleDetail *detail_newest_ = nullptr, *detail_made_ = nullptr;
    bool made_now_ = false, refused_ = false;
    // What the made picture shows, as long as nothing else is made: a refresh that asks for the same has it already.
    struct Made {
        std::uint64_t publication = 0;
        float part = 0;
        const void *picture = nullptr, *detail = nullptr;
        render::FrameWarp::Later later{};
        bool operator==(const Made&) const = default;
    };
    Made last_made_;
    bool kept_ = false;  // this refresh shows it again
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> beside_queue_;
    std::unique_ptr<render::GpuWork> beside_;  // the last to be made: what it works on goes after it
    bool beside_on_ = false, beside_refused_ = false;
};

}  // namespace ds2
