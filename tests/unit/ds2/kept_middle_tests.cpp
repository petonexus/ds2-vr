// The denser middle of the eyes is kept with its pair, on software D3D12. When that fails once, the session goes on without it and says why.
#include "ds2/own_frames.h"
#include "ds2/pair_guides.h"

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../render/region_bench.h"

namespace {

using bench::Check;
using bench::Must;
constexpr UINT kEye = 64, kHeight = 64;
constexpr auto kRead = render::kEyeInputState;

struct Frame {
    explicit Frame(bench::Gpu& gpu) {
        vectors = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
        depth = gpu.Texture(DXGI_FORMAT_R32G8X24_TYPELESS, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, kRead);
        picture = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, 4 * kEye, 2 * kHeight, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kOutput);
        for (auto& middle : middles) middle = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, 64, 64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kOutput);
    }
    void Pair(bench::Gpu& gpu, ds2::PairGuides& guides, std::uint64_t draw, UINT drawn = kEye) {
        const render::EyePlace right{drawn, drawn, kHeight};
        std::string why;
        auto* const own = render::EyeInput(vectors.Get(), right, why);
        decima::sky::Transfer way{};
        for (std::size_t eye = 0; eye < 2; ++eye) {
            for (std::size_t row = 0; row < 3; ++row) way.rows[eye * 12 + row * 4 + row] = 1;
            way.views[eye] = {{-1, 1, -1, 1}, {-1, 1, -1, 1}, .05f};
        }
        way.serial = static_cast<std::uint32_t>(draw);
        const auto* const kept = guides.Place(vectors.Get(), right, draw);
        Must(own && kept && render::SkyMotion(gpu.list.Get(), right, {own, vectors.Get(), kRead}, depth.Get(), kRead, {way.rows, way.closer, way.serial}, true, why, kept),
             "the motion of both eyes is there");
        guides.Keep(way, draw);
        Must(guides.Find(draw) != nullptr, "the pair is kept");
    }
    bool Middle(bench::Gpu& gpu, ds2::PairGuides& guides, std::uint64_t draw, bool both = true, UINT less = 0) {
        std::array<render::MiddleOutput, 2> eyes{};
        for (UINT eye = 0; eye < 2; ++eye)
            eyes[eye] = {both || !eye ? middles[eye].Get() : nullptr, {eye * kEye + 16, 16, 32 - less, 32 - less}, {eye * kEye, 0, kEye, kHeight}, eye * 2 * kEye, 2 * kEye, 2 * kHeight};
        std::string why;
        const bool kept = guides.KeepMiddle(gpu.list.Get(), vectors.Get(), picture.Get(), kOutput, eyes, draw, why);
        gpu.Finish();
        return kept;
    }
    // With one eye drawn in turn: what a larger DLSS made of these eyes.
    bool Stops(bench::Gpu& gpu, ds2::PairGuides& guides, std::uint64_t draw, std::array<bool, 2> eyes) {
        std::array<render::MiddleOutput, 2> larger{};
        for (UINT eye = 0; eye < 2; ++eye)
            if (eyes[eye]) larger[eye] = {middles[eye].Get(), {0, 0, kEye, kHeight}, {0, 0, kEye, kHeight}, 0, 2 * kEye, 2 * kHeight};
        std::string why;
        const bool kept = guides.KeepStops(gpu.list.Get(), vectors.Get(), picture.Get(), kOutput, larger, draw, "made: the whole eye", why);
        gpu.Finish();
        return kept;
    }
    static constexpr auto kOutput = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    bench::ComPtr<ID3D12Resource> vectors, depth, picture;
    std::array<bench::ComPtr<ID3D12Resource>, 2> middles;
};

void APairKnowsHowItsEyesStand(bench::Gpu& gpu) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    decima::sky::Transfer way{};
    way.drawn = {2 * kEye, kHeight};
    way.views = {{{{-1, .5f, -1, 1}, {}, .05f, {0, 1, 0}, 100}, {{-.5f, 1, -1, 1}, {}, .05f, {0, 1, 0}, 100}}};
    for (const std::uint64_t draw : {1u, 2u}) {
        Must(guides.Place(frame.vectors.Get(), {kEye, kEye, kHeight}, draw) != nullptr, "there is a place");
        guides.Keep(way, draw, {}, draw == 1 ? std::optional(98.25) : std::nullopt);
        const auto kept = guides.Find(draw);
        Must(kept != nullptr, "the pair is kept");
        const auto &left = kept->stands[0], &right = kept->stands[1];
        constexpr float kAcross = 1.5f / static_cast<float>(kEye), kDown = -2.f / static_cast<float>(kHeight);
        Check(left.lens == std::array{-1.f, 1.f, kAcross, kDown} && right.lens == std::array{-.5f, 1.f, kAcross, kDown}, "each eye has its own lens");
        Check(left.rise == way.views[0].rise && left.near_plane == .05f && left.feet == (draw == 1 ? -1.75f : render::kNoFeet), "and where the feet are, if anybody knows");
    }
}

void AMiddleThatFailedOnceIsNotTriedAgain(bench::Gpu& gpu) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    Check(guides.middle() == "off" && !guides.middle_wanted() && !guides.middle_refused(), "nothing is made for a session that makes no pictures of its own");
    guides.Want(true);
    Check(guides.middle() == "the headset takes no larger image" && !guides.middle_wanted() && !guides.middle_refused(), "nor for a headset that could not show it");
    guides.WantMiddle(false);
    Check(guides.middle() == "the headset takes no larger image" && guides.middle_refused(), "which the session says as it opens");
    guides.WantMiddle(true);
    Check(guides.middle() == "not yet" && guides.middle_wanted() && !guides.middle_refused(), "it waits for the first pair");

    frame.Pair(gpu, guides, 1);
    Check(frame.Middle(gpu, guides, 1) && guides.middle() == "made" && guides.Find(1)->middle.width == 64, "the pair holds its middle");
    Check(!frame.Middle(gpu, guides, 7) && guides.middle() == "made" && guides.middle_wanted(), "a pair that was not kept is no failure of it");

    frame.Pair(gpu, guides, 2);
    Check(!frame.Middle(gpu, guides, 2, false), "one eye alone is not kept");
    Check(guides.middle() == "no middle of both eyes" && !guides.middle_wanted(), "it is not tried again, and says why");
    Check(guides.Find(2) && !guides.Find(2)->middle.width && guides.wanted(), "the pair itself stays, for pictures as they were");

    guides.WantMiddle(false, "no memory");
    Check(guides.middle() == "no memory" && guides.middle_refused(), "a session that has no room for it says so");
    guides.WantMiddle(true);
    Check(guides.middle() == "not yet" && guides.middle_wanted() && !guides.middle_refused(), "the next session tries anew");
}

// The game draws another share of its picture from one pair to the next, and nothing new is made for it.
void AnotherShareFindsTheSameRoom(bench::Gpu& gpu) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    guides.WantMiddle(true);
    std::array<ID3D12Resource*, 3> had{};
    const auto of = [&](std::uint64_t draw) {
        const auto pair = guides.Find(draw);
        return std::array{pair->motion.depth.Get(), pair->motion.motion.Get(), pair->middle.plain.Get()};
    };
    for (std::uint64_t draw = 1; draw <= ds2::PairGuides::kPlaces; ++draw) {
        frame.Pair(gpu, guides, draw);
        Must(frame.Middle(gpu, guides, draw), "each place holds a pair");
        if (draw == 1) had = of(draw);
    }
    constexpr std::uint64_t next = ds2::PairGuides::kPlaces + 1;
    frame.Pair(gpu, guides, next, kEye - 16);
    Must(frame.Middle(gpu, guides, next, true, 1), "the oldest place takes the next one");
    Check(guides.Find(next)->motion.width == kEye - 16 && of(next) == had, "a smaller pair is kept in the corner of the same textures");
}

// Two pairs are waiting for the card, two are in use by the headset. They need a fifth place to write the next
// one. A late reader can extend that by one place without giving up any of the last four pictures.
void ReuseAfterDisplay(bench::Gpu& gpu, bool slow) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    guides.WantMiddle(true);
    std::array<std::shared_ptr<const ds2::PairGuide>, 2> reading;
    std::shared_ptr<const ds2::PairGuide> first;
    std::set<ID3D12Resource*> depths, motions, middles;
    for (std::uint64_t draw = 1; draw <= 32; ++draw) {
        frame.Pair(gpu, guides, draw);
        Must(frame.Middle(gpu, guides, draw), "both views keep their detail");
        const auto written = guides.Written(draw);
        depths.insert(written->motion.depth.Get());
        motions.insert(written->motion.motion.Get());
        middles.insert(written->middle.dense.Get());
        for (std::uint64_t i = 1; i <= 4 && i < draw; ++i) {
            const auto previous = guides.Find(draw - i);
            Must(previous && previous->draw == draw - i && previous->serial == draw - i, "a recent pair still has its original motion");
        }
        if (draw > 2) {
            const auto shown = guides.Find(draw - 2, true);
            Must(shown && shown->middle.width && shown->motion.width == kEye, "a delayed picture still has both fields");
            reading[draw % 2] = shown;
            if (slow && draw == 3) first = shown;
        }
        if (first) Must(first->draw == 1 && first->motion.depth != written->motion.depth, "a slow reader keeps its own motion");
    }
    const std::size_t needed = slow ? 6 : 5;
    std::printf("distinct textures for %s: %zu depth, %zu motion, %zu detail\n", slow ? "slow reader" : "two readers",
                depths.size(), motions.size(), middles.size());
    Check(depths.size() == needed && motions.size() == needed && middles.size() == needed,
          "reuse completed textures before allocating spares");
    Check(!guides.refused() && guides.kept() == 32, "no pair was skipped to save memory");
}

// An occasional second view must not make every place twice as wide. With seven places the old rotation used
// exactly one wide place here. Blindly preferring a five-place rotation eventually widened all five.
void OccasionalBoth(bench::Gpu& gpu, std::size_t readers, unsigned period = 7) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    std::vector<std::shared_ptr<const ds2::PairGuide>> held(readers);
    std::set<ID3D12Resource*> wide, narrow;
    guides.Hurry(period > 7);
    for (std::uint64_t draw = 1; draw <= 10 * period; ++draw) {
        const bool single = draw % period != 0;
        const auto* motion = guides.Place(frame.vectors.Get(), {kEye, kEye, kHeight}, draw, single);
        Must(motion && motion->depth && motion->motion, "the change of view count never loses a pair");
        const auto width = motion->motion->GetDesc().Width;
        Must(width >= (single ? kEye : 2 * kEye), "enough motion for each view");
        (width == kEye ? narrow : wide).insert(motion->motion.Get());
        decima::sky::Transfer way{};
        way.serial = static_cast<std::uint32_t>(draw);
        guides.Keep(way, draw);
        if (draw > 2) {
            auto shown = guides.Find(draw - 2, true);
            Must(shown && shown->serial == draw - 2, "the completed frame still has its own guide");
            held[draw % readers] = std::move(shown);
        }
    }
    std::printf("alternating with %zu readers: %zu narrow, %zu wide\n", readers, narrow.size(), wide.size());
    Check(wide.size() == 1 && narrow.size() <= 6 && !guides.refused(), "one wide motion set serves the occasional second view");
}

// A backlog can come back every few seconds. Recreating depth and motion at the next
// one would put allocations on the draw thread just when the game was already late.
void RepeatedBacklog(bench::Gpu& gpu, bool tight, unsigned gap) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    guides.Hurry(tight);
    std::array<std::shared_ptr<const ds2::PairGuide>, ds2::PairGuides::kPlaces> burst;
    std::array<std::shared_ptr<const ds2::PairGuide>, 2> reading;
    std::array<bench::ComPtr<ID3D12Resource>, ds2::PairGuides::kPlaces> warm;
    for (unsigned draw = 1; draw <= gap * 3; ++draw) {
        const auto step = (draw - 1) % gap;
        if (step == burst.size()) burst = {};
        const auto* motion = guides.Place(frame.vectors.Get(), {kEye, kEye, kHeight}, draw);
        Must(motion != nullptr, "room for each pair during the backlog");
        guides.Keep({}, draw);
        if (draw > 2) {
            auto old = guides.Find(draw - 2, true);
            Must(old && old->draw == draw - 2, "a delayed pair retains its guide");
            reading[draw % reading.size()] = old;
        }
        if (step < burst.size()) burst[step] = guides.Written(draw);
        // Hold only the resources to distinguish a new allocation even if a pointer is reused.
        if (draw <= warm.size()) warm[draw - 1] = motion->motion;
        else Must(std::ranges::find(warm, motion->motion) != warm.end(), "no new allocation on a recurring backlog of the same shape");
    }
    Check(!guides.refused(), "subsequent backlogs use the same seven textures");
}

// A burst reached every place. After it the game uses only five, perhaps at another scale.
// A reader outliving the burst must see its original texture until it lets go.
void AfterABurst(bench::Gpu& gpu, bool tight, UINT width) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    guides.WantMiddle(true);
    std::array<std::shared_ptr<const ds2::PairGuide>, ds2::PairGuides::kPlaces> pinned;
    for (std::uint64_t draw = 1; draw <= pinned.size(); ++draw) {
        frame.Pair(gpu, guides, draw);
        Must(frame.Middle(gpu, guides, draw), "the burst keeps every middle");
        pinned[draw - 1] = guides.Find(draw, true);
    }
    auto late = pinned.back();
    pinned = {};
    guides.Hurry(tight);
    guides.WantMiddle(false);
    const auto dense = late->middle.dense;
    Must(dense != nullptr, "the slow reader has its detail");
    std::array<bench::ComPtr<ID3D12Resource>, 5> buffers{frame.vectors};
    for (std::size_t i = 1; i < buffers.size(); ++i)
        buffers[i] = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
    const unsigned until = tight ? 36 : 318;
    std::array<std::shared_ptr<const ds2::PairGuide>, 2> reading;
    std::set<ID3D12Resource*> steady;
    for (std::uint64_t draw = pinned.size() + 1; draw <= until + 40; ++draw) {
        const auto* motion = guides.Place(buffers[(draw - 1) % buffers.size()].Get(), {width, width, kHeight}, draw);
        Must(motion && motion->width == width, "the route recovers without skipping a pair");
        guides.Keep({}, draw);
        if (draw > pinned.size() + 2) {
            reading[draw % 2] = guides.Find(draw - 2, true);
            Must(reading[draw % 2] && reading[draw % 2]->draw == draw - 2, "no early retirement");
        }
        if (draw == until) {
            Must(late->draw == pinned.size() && late->middle.dense == dense && guides.holds_middles(), "a held texture stays live");
            late.reset();
        }
        if (draw > until + 10) steady.insert(motion->motion.Get());
    }
    Check(!guides.holds_middles(), "even a place the new route skips gives back old detail after its reader leaves");
    dense->AddRef();
    Check(dense->Release() == 1, "no other game buffer holds the retired texture by name");
    Check(steady.size() == 5 && !guides.refused(), "a temporary backlog does not permanently need seven motion sets");
}

void BothThenSingle(bench::Gpu& gpu) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    std::set<ID3D12Resource*> unique;
    std::array<std::shared_ptr<const ds2::PairGuide>, 2> held;
    for (std::uint64_t draw = 1; draw <= 40; ++draw) {
        const bool single = draw > 6 && draw % 4 == 0;
        const auto* motion = guides.Place(frame.vectors.Get(), {kEye, kEye, kHeight}, draw, single);
        Must(motion && motion->depth && motion->motion, "a slot for the wide route");
        unique.insert(motion->motion.Get());
        guides.Keep({}, draw);
        if (draw > 2) held[draw % 2] = guides.Find(draw - 2, true);
    }
    Check(unique.size() == 5, "a single view fits into idle wide textures without opening or resizing any");
}

// The forms of the picture follow one another. None finds what another one kept, and what one of them needed goes back.
void EachFormKeepsItsOwn(bench::Gpu& gpu) {
    ds2::PairGuides guides;
    Frame frame(gpu);
    guides.Want(true);
    guides.WantMiddle(true);
    std::uint64_t draw = 0;
    const auto pairs = [&](int form, int count) {
        for (int i = 0; i < count; ++i) {
            frame.Pair(gpu, guides, ++draw);
            const auto alone = std::array{draw % 2 == 0, draw % 2 != 0};
            if (form == 0) Must(frame.Middle(gpu, guides, draw), "today's middles");
            if (form == 3) Must(frame.Stops(gpu, guides, draw, i % 5 == 4 ? std::array{true, true} : alone), "the larger eyes");
            const auto& middle = guides.Find(draw)->middle;
            Must(form == 0 ? middle.width && !middle.has[0] && !middle.has[1] : form == 3 ? middle.width && (middle.has[0] || middle.has[1]) && middle.ebb == 0 : !middle.width && !middle.has[0] && !middle.has[1],
                 "each pair has what its own form made, and nothing else");
            if (form == 3 && i % 5 != 4) Must(middle.has[0] == alone[0] && middle.has[1] == alone[1], "of the eye that was drawn");
        }
    };
    const auto held = [&](const auto& has) {
        int count = 0;
        for (std::uint64_t i = draw; i && i + ds2::PairGuides::kPlaces > draw; --i) count += has(guides.Find(i)->middle);
        return count;
    };
    const auto stops = [](const render::PairMiddle& middle) { return middle.stops[0] || middle.stops[1]; };
    for (int round = 0; round < 3; ++round) pairs(0, 8), pairs(3, 16), pairs(2, 8);
    pairs(0, 8);
    Check(guides.middle() == "made" && guides.middle_wanted(), "0, 3, 2 and 0 again: today's middles come back each time");
    Check(held(stops) > 0, "the textures wait for him to come back");
    const auto middles = [](const render::PairMiddle& middle) { return middle.dense || middle.plain; };
    constexpr int kTen = 300 + 2 * static_cast<int>(ds2::PairGuides::kPlaces);
    pairs(0, kTen);
    Check(!held(stops) && held(middles) == ds2::PairGuides::kPlaces, "ten seconds later their memory is given back");
    pairs(3, 200);
    Check(held(middles) > 0, "today's textures wait too while he compares");
    bench::ComPtr<ID3D12Resource> last = guides.Find(draw)->middle.dense;
    Must(last != nullptr, "one of them");
    pairs(3, kTen - 200);
    Check(!held(middles) && held(stops) == ds2::PairGuides::kPlaces, "and are given back when the larger eyes stay");
    Check(!guides.holds_middles(), "which the guides know");
    pairs(3, 32);
    Check(last.Reset() == 0, "nothing holds them any more, the game's texture neither");
    guides.Hurry(true);
    pairs(3, 40);
    Check(held(stops) == ds2::PairGuides::kPlaces, "on a card that is nearly full the form of now keeps its own");
    pairs(0, 40);
    Check(!held(stops) && held(middles) == ds2::PairGuides::kPlaces, "and what the other one left is gone within a second or so");
    guides.Hurry(false);
    pairs(0, 8);
    Check(guides.middle() == "made" && held(middles) == ds2::PairGuides::kPlaces && guides.holds_middles(), "they are made anew when today's form comes back");

    pairs(3, 2);
    Check(guides.middle() == "made: the whole eye", "the status says what is made larger");
    frame.Pair(gpu, guides, ++draw);
    Check(!frame.Stops(gpu, guides, draw, {false, false}) && guides.middle() == "no larger eye of this pair" && guides.middle_wanted(), "or why nothing is, and today's middles stay wanted");
    pairs(0, 1);
    Check(guides.middle() == "made", "which are made as ever");
}

void AQualityWithoutAMiddleSaysSo() {
    ds2::PairGuides guides;
    guides.Want(true);
    guides.WantMiddle(true);
    guides.RestMiddle("not below 55 %");
    Check(guides.middle() == "not below 55 %" && guides.middle_wanted(), "it says why there is none, and comes back with the quality");
    guides.WantMiddle(false, "no memory");
    guides.RestMiddle("not below 55 %");
    Check(guides.middle() == "no memory" && !guides.middle_wanted(), "what stopped it for the session stays told");
}

// The slider leaves its textures with the game's picture. Those of one quality never stand in the way of another's.
void EachQualityFindsItsTextures(bench::Gpu& gpu) {
    Frame frame(gpu);
    std::string why;
    const auto of = [&](UINT width, UINT height, UINT full) {
        const auto made = render::MiddleOfEye(frame.picture.Get(), frame.vectors.Get(), nullptr, 0, width, height, full, full, why);
        Must(made.has_value(), "the textures of one quality");
        return *made;
    };
    const auto low = of(24, 24, 48), high = of(32, 32, 48), flatter = of(32, 24, 48);
    const auto size = low.output->GetDesc();
    Check(size.Width == 48 && size.Height == 48 && low.motion->GetDesc().Width == 24, "drawn at one size, made at another");
    Check(high.output == low.output && flatter.output == low.output, "one output for all that come out as large");
    Check(high.motion != low.motion && flatter.motion != high.motion && flatter.motion->GetDesc().Height == 24, "what goes in is there in each size, however alike");
    Check(of(24, 24, 48).motion == low.motion, "and is found again");
}

void ItComesWithTheModsOwnFrames() {
    const auto asked = [](const wchar_t* middle) { return SetEnvironmentVariableW(L"DS2VR_OWN_MIDDLE", middle), ds2::OwnFrames::MiddleAsked(); };
    Check(asked(nullptr) && asked(L"1") && asked(L"yes"), "nobody has to ask for it");
    Check(!asked(L"0"), "a trial can leave it out");
    SetEnvironmentVariableW(L"DS2VR_OWN_MIDDLE", nullptr);

    ds2::PairGuides guides;
    guides.Want(true);
    guides.WantMiddle(false, "left out");
    Check(guides.middle() == "left out" && !guides.middle_wanted(), "without it nothing is made, and the status says why");
}

}  // namespace

int main() {
    ItComesWithTheModsOwnFrames();
    AQualityWithoutAMiddleSaysSo();
    bench::Gpu gpu;
    APairKnowsHowItsEyesStand(gpu);
    AMiddleThatFailedOnceIsNotTriedAgain(gpu);
    AnotherShareFindsTheSameRoom(gpu);
    ReuseAfterDisplay(gpu, false);
    ReuseAfterDisplay(gpu, true);
    OccasionalBoth(gpu, 2);
    OccasionalBoth(gpu, 3);
    OccasionalBoth(gpu, 2, 43);
    BothThenSingle(gpu);
    RepeatedBacklog(gpu, true, 60);
    RepeatedBacklog(gpu, false, 330);
    AfterABurst(gpu, true, kEye - 16);
    AfterABurst(gpu, false, kEye - 16);
    AfterABurst(gpu, true, kEye);
    EachQualityFindsItsTextures(gpu);
    EachFormKeepsItsOwn(gpu);
}
