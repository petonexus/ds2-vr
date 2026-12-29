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

void PairGuides::Name(ID3D12Resource* vectors, std::size_t place) {
    const auto& guide = *places_[place];
    unsigned texture = 0;
    // Those of the middle go when nobody needs them any more, and their names with them.
    for (auto* held : {guide.motion.depth.Get(), guide.motion.motion.Get(), guide.middle.dense.Get(), guide.middle.plain.Get(), guide.middle.stops[0].Get(), guide.middle.stops[1].Get(),
                       guide.middle.plants.Get()}) {
        const auto name = NameOf(place, texture++);
        Microsoft::WRL::ComPtr<IUnknown> has;
        UINT size = sizeof(IUnknown*);
        if (FAILED(vectors->GetPrivateData(name, &size, has.GetAddressOf()))) has.Reset();
        if (has.Get() != held) vectors->SetPrivateDataInterface(name, held);
    }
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
        if (!old.textures.empty()) replaced_.push_back(std::move(old));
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
        if (!old.textures.empty()) replaced_.push_back(std::move(old));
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
    if (hurry_ && complete_.size() > render::FrameRing::kRecent) complete_.pop_front();
    std::size_t place = kPlaces;
    for (std::size_t i = 0; i < kPlaces; ++i) {
        auto& at = places_[i];
        if (!at) at = std::make_shared<PairGuide>();
        if (at.use_count() == 1 && (place == kPlaces || at->draw < places_[place]->draw)) place = i;
    }
    if (place == kPlaces) {
        ++refused_;
        return nullptr;
    }
    auto& guide = *places_[place];
    guide.draw = 0;
    guide.middle.width = 0;
    guide.middle.has = {};
    Replaced old{{}, draw};
    const auto go = [&](Microsoft::WRL::ComPtr<ID3D12Resource>& texture, std::uint64_t last) {
        if (texture && draw > last + (hurry_ ? kSoon : kUnused)) old.textures.push_back(std::move(texture));
    };
    for (auto& texture : guide.middle.stops) go(texture, stops_);
    go(guide.middle.dense, middles_), go(guide.middle.plain, middles_), go(guide.middle.plants, std::max(middles_, stops_));
    holds_middles_ = std::any_of(places_.begin(), places_.end(), [](const auto& at) { return at && at->middle.dense; });
    const bool room = render::RoomFor(vectors, right, guide.motion, old.textures, single);
    if (!old.textures.empty()) replaced_.push_back(std::move(old));
    Name(vectors, place);
    if (!room) {
        ++refused_;
        return nullptr;
    }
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

std::shared_ptr<const PairGuide> PairGuides::Find(std::uint64_t draw) const {
    if (!draw) return nullptr;
    {
        const std::lock_guard lock(lock_);
        for (const auto& at : complete_) if (at->draw == draw) return at;
    }
    // A reader can hold a picture before it asks for motion. Once the reconstructed guide
    // has expired, the original single view only covers one eye even though its serial matches.
    const auto written = Written(draw);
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
