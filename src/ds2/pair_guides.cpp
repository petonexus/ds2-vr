#include "ds2/pair_guides.h"

#include <algorithm>
#include <utility>

#include "render/eye_stops.h"
#include "render/frame_ring.h"

namespace ds2 {
namespace {

// One name for each texture of each place, under which the game's own texture holds it.
GUID NameOf(std::size_t place, unsigned texture) {
    return {0x3f1f0d6a, 0x52c4, 0x4b0e, {0x9a, 0x37, 0x6d, 0x51, 0xe0, 0x8b, static_cast<unsigned char>(place), static_cast<unsigned char>(texture)}};
}

render::Stand StandOf(const decima::sky::Transfer& way, std::size_t eye, std::optional<double> feet) {
    const auto& view = way.views[eye];
    const float across = static_cast<float>(way.drawn.width / 2), down = static_cast<float>(way.drawn.height);
    if (across < 1 || down < 1) return {};
    const auto& [left, right, bottom, top] = view.now;
    return {{left, top, (right - left) / across, (bottom - top) / down}, view.rise, view.near_plane, feet ? static_cast<float>(*feet - view.height) : render::kNoFeet};
}

}  // namespace

void PairGuides::Name(ID3D12Resource* vectors, std::size_t place, bool clear_old) {
    const auto& guide = *places_[place];
    unsigned texture = 0;
    // Those of the middle go when nobody needs them any more, and their names with them.
    for (auto* held : {guide.motion.depth.Get(), guide.motion.motion.Get(), guide.middle.dense.Get(), guide.middle.plain.Get(), guide.middle.stops[0].Get(), guide.middle.stops[1].Get(),
                       guide.middle.plants.Get()}) {
        const auto name = NameOf(place, texture++);
        Microsoft::WRL::ComPtr<IUnknown> has;
        UINT size = sizeof(IUnknown*);
        if (FAILED(vectors->GetPrivateData(name, &size, has.GetAddressOf()))) has.Reset();
        if (has.Get() != held && (!clear_old || has)) vectors->SetPrivateDataInterface(name, clear_old ? nullptr : held);
    }
}

// The game can rotate its vector textures. Each one remembers which changes it
// has seen. Drop old names when it comes back, without keeping a game resource
// alive here or dereferencing an address from an earlier draw.
void PairGuides::ClearOldNames(ID3D12Resource* vectors, std::size_t writing) {
    if (!revision_) return;
    const auto name = NameOf(kPlaces, 0);
    std::uint64_t seen = 0;
    UINT size = sizeof(seen);
    if (FAILED(vectors->GetPrivateData(name, &size, &seen)) || size != sizeof(seen) || seen > revision_) seen = 0;
    if (seen == revision_) return;
    for (std::size_t i = 0; i < kPlaces; ++i)
        if (i != writing && retired_[i] > seen) Name(vectors, i, true);
    vectors->SetPrivateData(name, sizeof(revision_), &revision_);
}

void PairGuides::WantMiddle(bool on, std::string_view why) {
    const std::scoped_lock lock(lock_);
    middle_wanted_ = on;
    told_ = true;
    middle_ = why;
}

void PairGuides::RestMiddle(std::string_view why) {
    const std::scoped_lock lock(lock_);
    if (middle_wanted_ && middle_ != why) middle_ = why;
}

std::string PairGuides::middle() const {
    const std::scoped_lock lock(lock_);
    if (!middle_.empty()) return middle_;
    return !wanted_ ? "off" : middle_wanted_ ? "not yet" : "the headset takes no larger image";
}

bool PairGuides::KeepMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, ID3D12Resource* picture, D3D12_RESOURCE_STATES state,
                            const std::array<render::MiddleOutput, 2>& eyes, std::uint64_t draw, std::string& why) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || !draw) {
        why = "the pair is not known";
        return false;
    }
    for (std::size_t place = 0; place < kPlaces; ++place) {
        if (!places_[place] || places_[place]->draw != draw) continue;
        Replaced old{{}, draw};
        render::MarkPlants(list, picture, places_[place]->motion, places_[place]->stands, eyes, places_[place]->middle, old.textures);
        const bool kept = render::KeepMiddle(list, picture, state, eyes, places_[place]->middle, old.textures, why);
        if (!old.textures.empty()) Retired(place), replaced_.push_back(std::move(old));
        Name(vectors, place);
        middles_ = draw;
        middle_wanted_ = kept;  // what failed once would fail for every pair, and cost time in each
        middle_ = kept ? "made" : why;
        return kept;
    }
    why = "nothing was kept of the pair";
    return false;
}

bool PairGuides::KeepStops(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, ID3D12Resource* picture, D3D12_RESOURCE_STATES state,
                           const std::array<render::MiddleOutput, 2>& eyes, std::uint64_t draw, std::string_view made, std::string& why, bool more) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || !draw) {
        why = "the pair is not known";
        return false;
    }
    for (std::size_t place = 0; place < kPlaces; ++place) {
        if (!places_[place] || places_[place]->draw != draw) continue;
        Replaced old{{}, draw};
        render::MarkPlants(list, picture, places_[place]->motion, places_[place]->stands, eyes, places_[place]->middle, old.textures);
        const bool kept = render::KeepStops(list, picture, state, eyes, places_[place]->middle, old.textures, why, more);
        if (!old.textures.empty()) Retired(place), replaced_.push_back(std::move(old));
        Name(vectors, place);
        stops_ = draw;
        if (middle_wanted_) middle_ = kept ? made : std::string_view(why);
        return kept;
    }
    why = "nothing was kept of the pair";
    return false;
}

const render::PairMotion* PairGuides::Place(ID3D12Resource* vectors, render::EyePlace right, std::uint64_t draw, bool single) {
    // It waits, as Keep does right after it: a reader holds the lock for microseconds, and with one eye a pair without a place is not shown at all.
    const std::lock_guard lock(lock_);
    next_ = kPlaces;
    if (!draw) {
        ++refused_;
        return nullptr;
    }
    std::erase_if(replaced_, [&](const Replaced& old) { return draw > old.draw + kSettled; });
    // They may hold a place each, and while the game draws both eyes nothing newer drives them out.
    std::erase_if(complete_, [&](const auto& at) { return draw > at->draw + kFound; });
    // Keep the motion of every published picture until the next draw starts. Without the larger map the cache
    // can also hold a fourth, older pair. Under pressure let that slot serve the next write instead of opening
    // a fifth one. The card and slow readers keep their own references until they finish.
    const bool tight = hurry_;
    if (tight && complete_.size() > render::FrameRing::kRecent) complete_.pop_front();
    // A second view can come back at intervals. Keep its room between them instead of
    // repeatedly allocating it under pressure while the game alternates the two forms.
    shapes_[single ? 1 : 0] = draw;
    const auto other = shapes_[single ? 0 : 1];
    const bool mixed = other && draw <= other + kUnused;
    const auto idle_after = tight && !mixed ? 2 * kSettled : kUnused;
    std::size_t place = kPlaces, narrow = kPlaces, wide = kPlaces, wide_count = 0, idle = kPlaces;
    for (std::size_t i = 0; i < kPlaces; ++i) {
        auto& at = places_[i];
        if (!at) at = std::make_shared<PairGuide>();
        const bool same = at->motion.width == right.width && at->motion.height == right.height;
        if (same && last_[i].fits_both) ++wide_count;
        if (at.use_count() != 1) continue;
        if (place == kPlaces || at->draw < places_[place]->draw) place = i;
        // A backlog of the same shape can recur. Keep its motion textures warm:
        // their allocation would fall on the next draw that was already late.
        if (!same && at->draw && draw > at->draw && draw - at->draw > idle_after &&
            (idle == kPlaces || at->draw < places_[idle]->draw)) idle = i;
        if (!same || !last_[i].arrived || draw <= at->draw || draw - at->draw <= kFound) continue;
        auto& reuse = last_[i].fits_both ? wide : narrow;
        if (reuse == kPlaces || at->draw > places_[reuse]->draw) reuse = i;
    }
    if (place == kPlaces) {
        ++refused_;
        return nullptr;
    }
    // Keep a wide slot for pairs that need both views. Rotating blindly can grow every single-view texture
    // on a route that needs only one wide set. A picture can wait in the ring without holding its guide,
    // so use_count alone does not show that it has already reached the headset.
    if (single && narrow != kPlaces) place = narrow;
    else if (wide != kPlaces && (!single || wide_count > 1)) place = wide;
    // Favor the most recent safe places. Retire at most one obsolete size per draw,
    // after readers and the card have finished, including its names on the game's texture.
    if (idle != kPlaces && idle != place) {
        *places_[idle] = {};
        last_[idle] = {};
        Retired(idle);
    }
    auto& guide = *places_[place];
    const bool finished = last_[place].arrived && draw > guide.draw && draw - guide.draw > kFound;
    const bool already_wide = last_[place].fits_both && guide.motion.width == right.width && guide.motion.height == right.height;
    last_[place] = {};
    guide.draw = 0;
    guide.middle.width = 0;
    guide.middle.has = {};
    Replaced old{{}, draw};
    const auto go = [&](Microsoft::WRL::ComPtr<ID3D12Resource>& texture, std::uint64_t last) {
        if (texture && draw > last + (tight ? kSoon : kUnused)) old.textures.push_back(std::move(texture));
    };
    const auto trim = [&](render::PairMiddle& middle) {
        for (auto& texture : middle.stops) go(texture, stops_);
        go(middle.dense, middles_), go(middle.plain, middles_), go(middle.plants, std::max(middles_, stops_));
    };
    trim(guide.middle);
    if (tight || (stops_ && draw > stops_ + kUnused) || (middles_ && draw > middles_ + kUnused)) {
        for (std::size_t i = 0; i < kPlaces; ++i) {
            const auto& at = places_[i];
            if (i == place || at.use_count() != 1 || !at->draw || draw <= at->draw + kSettled) continue;
            const auto before = old.textures.size();
            trim(at->middle);
            if (before != old.textures.size()) {
                at->middle.width = 0;
                at->middle.has = {};
                Retired(i);
            }
        }
    }
    holds_middles_ = std::any_of(places_.begin(), places_.end(), [](const auto& at) { return at && at->middle.dense; });
    const bool room = render::RoomFor(vectors, right, guide.motion, old.textures, single);
    // The ring fence and the last reader account for the old resources. A place with
    // no such confirmation still gets the original grace period before releasing them.
    if (!old.textures.empty()) {
        Retired(place);
        if (!finished) replaced_.push_back(std::move(old));
    }
    ClearOldNames(vectors, place);
    Name(vectors, place);
    if (!room) {
        ++refused_;
        return nullptr;
    }
    last_[place].fits_both = !single || already_wide;
    next_ = place;
    return &guide.motion;
}

void PairGuides::Keep(const decima::sky::Transfer& way, std::uint64_t draw, const std::optional<render::BuildFrame>& turn, std::optional<double> feet) {
    const std::lock_guard lock(lock_);
    if (next_ == kPlaces || !places_[next_]) return;
    auto& guide = *places_[std::exchange(next_, kPlaces)];
    guide.serial = way.serial;
    guide.views = way.views;
    guide.turn = turn;
    for (std::size_t eye = 0; eye < 2; ++eye) guide.camera[eye] = decima::sky::WholeWay(way, eye), guide.stands[eye] = StandOf(way, eye, feet);
    guide.draw = draw;
    ++kept_;
}

std::shared_ptr<const PairGuide> PairGuides::Find(std::uint64_t draw, bool arrived) {
    if (!draw) return nullptr;
    const std::lock_guard lock(lock_);
    std::shared_ptr<const PairGuide> written;
    for (std::size_t i = 0; i < kPlaces; ++i) {
        if (!places_[i] || places_[i]->draw != draw) continue;
        if (arrived) last_[i].arrived = true;
        written = places_[i];
        break;
    }
    for (const auto& at : complete_) if (at->draw == draw) return at;
    // A reader can hold a picture before it asks for motion. Once the reconstructed guide
    // has expired, the original single view only covers one eye even though its serial matches.
    if (written && written->turn && written->turn->drawn[0] != written->turn->drawn[1]) return nullptr;
    return written;
}

void PairGuides::Complete(std::shared_ptr<const PairGuide> pair) {
    const std::lock_guard lock(lock_);
    // A pair that shares its detail with what the game wrote holds that place too, and there are only kPlaces of them.
    const std::size_t most = pair->middle.width ? 3 : 4;
    complete_.push_back(std::move(pair));
    while (complete_.size() > most) complete_.pop_front();
}

std::shared_ptr<const PairGuide> PairGuides::Written(std::uint64_t draw) const {
    if (!draw) return nullptr;
    const std::lock_guard lock(lock_);
    for (const auto& at : places_) {
        if (at && at->draw == draw) return at;
    }
    return nullptr;
}

void PairGuides::Forget() {
    const std::lock_guard lock(lock_);
    wanted_ = false;
    places_ = {};
    last_ = {};
    shapes_ = {};
    retired_ = {};
    holds_middles_ = false;
    complete_.clear();
    next_ = kPlaces;
    // The card may still write these, and nothing else holds them: they stay for the rest of the game.
    for (auto& old : replaced_)
        for (auto& texture : old.textures) texture.Detach();
    replaced_.clear();
}

PairGuides& GamePairGuides() {
    static PairGuides guides;
    return guides;
}

}  // namespace ds2
