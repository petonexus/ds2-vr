// One eye drawn in turn with a larger DLSS, from what the game wrote to what the made frames take, on software D3D12: each pair on view has the
// detail of both eyes, nothing that is still read is written again, and the places for the pairs never run out.
#include "ds2/eye_builds.h"
#include "ds2/one_eye.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <string>
#include <thread>

#include "ds2/picture_form.h"
#include "../render/region_bench.h"

namespace {

using bench::Check;
using bench::Must;
constexpr UINT kDrawn = 64, kShown = 128;  // of an eye, each way
constexpr std::array<std::array<float, 4>, 2> kParts{{{0, 0, .875f, 1}, {.125f, 0, .875f, 1}}};  // what the headset is shown of each eye
constexpr auto kRead = render::kEyeInputState;
constexpr auto kOutput = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

struct Game {
    explicit Game(bench::Gpu& on) : gpu(on) {
        vectors = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kDrawn, kDrawn, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
        depth = gpu.Texture(DXGI_FORMAT_R32G8X24_TYPELESS, 2 * kDrawn, kDrawn, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, kRead);
        light = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, 2 * kShown, kShown, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kOutput);
        for (auto& one : larger) one = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, 192, 192, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kOutput);
        shown = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kShown, kShown, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        to = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kShown, kShown, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    live::Presented Shown() const { return {gpu.device.Get(), gpu.queue.Get(), shown.Get(), 0, 0, 0}; }

    // What the render thread does for a pair. False: no place was free.
    bool Draw(std::uint64_t draw, std::array<bool, 2> drawn, bool dense, bool paired = false) {
        const render::EyePlace right{kDrawn, kDrawn, kDrawn};
        std::string why;
        auto& guides = ds2::GamePairGuides();
        const auto* const kept = guides.Place(vectors.Get(), right, draw);
        if (!kept) return false;
        decima::sky::Transfer way{};
        render::BuildFrame turn;
        for (std::size_t eye = 0; eye < 2; ++eye) {
            for (std::size_t row = 0; row < 3; ++row) way.rows[eye * 12 + row * 4 + row] = 1;
            way.views[eye] = {{-1, 1, -1, 1}, {-1, 1, -1, 1}, .05f};
            turn.eyes[eye] = {{-1, 1, -1, 1}, {-1, 1, -1, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {eye ? .032 : -.032, 0, 0}, .05f};
            turn.leads[eye] = {turn.eyes[eye], 2. / 30};
        }
        way.serial = turn.serial = static_cast<std::uint32_t>(draw);
        turn.seconds = static_cast<double>(draw) / 30;
        turn.drawn = drawn, turn.paired = paired;
        if (dense) turn.parts = kParts;
        auto* const own = render::EyeInput(vectors.Get(), right, why);
        Must(own && render::SkyMotion(gpu.list.Get(), right, {own, vectors.Get(), kRead}, depth.Get(), kRead, {way.rows, way.closer, way.serial}, true, why, kept), "the motion is there");
        guides.Keep(way, draw, turn);
        if (dense) {
            std::array<render::MiddleOutput, 2> made{};
            for (UINT eye = 0; eye < 2; ++eye) {
                const UINT tile = drawn[0] && drawn[1] ? eye : 0;
                const auto from = static_cast<UINT>(kParts[eye][0] * kDrawn), wide = static_cast<UINT>(kParts[eye][2] * kDrawn);
                if (drawn[eye]) made[eye] = {larger[eye].Get(), {tile * kDrawn + from, 0, wide, kDrawn}, {tile * kDrawn, 0, kDrawn, kDrawn}, tile * kShown, kShown, kShown, true};
            }
            Must(guides.KeepStops(gpu.list.Get(), vectors.Get(), light.Get(), kOutput, made, draw, "made", why), "what the larger eyes add is kept");
        }
        gpu.Finish();
        return true;
    }

    bench::Gpu& gpu;
    bench::ComPtr<ID3D12Resource> vectors, depth, light, shown, to;
    std::array<bench::ComPtr<ID3D12Resource>, 2> larger;
};

unsigned Holders(ID3D12Resource* texture) {
    texture->AddRef();
    return texture->Release();
}

// The light texture has the same dimensions as the presented image but its format cannot seed an eye.
// Exercise the real asynchronous rejection on WARP. Do not put this unsupported image on the command list.
void CannotBuild(bench::Gpu& gpu) {
    using namespace ds2;
    Game game(gpu);
    EyeBuilds builds;
    const live::Presented unsupported{gpu.device.Get(), gpu.queue.Get(), game.light.Get(), 0, 0, 0};
    int attempts = 0;
    const EyeBuilds::Log log = [&](const std::string& line) {
        if (line.find("no eye can be made") != std::string::npos) ++attempts;
    };
    const auto failed = [] { return WholeEyesReport().find("\"build_failed\": true") != std::string::npos; };
    std::uint64_t tick = 100;
    HoldWholeEyes({});
    for (const int free : {5000, 1800}) {
        ChoosePictureForm(PictureForm::Sharp);
        TellCardRoom(5000, false, ++tick);
        ChoosePictureForm(PictureForm::OneEye);
        TellCardRoom(800, false, ++tick);
        Check(!failed() && !MayPrepareEye() && OneEyeShort(), "a fresh request still needs memory");
        if (free == 1800) RefuseWholeEyes("no larger DLSS image");
        TellCardRoom(free, false, tick += 4000);
        TellCardRoom(free, false, tick += 4000);
        Must(free == 5000 ? LargerEyeFits() : MayPrepareEye(), "the maker was admitted before its rejection");
        const int expected = attempts + 1;
        for (int i = 0; i < 1000 && attempts < expected; ++i) {
            builds.For(unsupported, tick, log);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        Must(attempts == expected, "the unsupported output reached the maker");
        Check(failed() && OneEyeShort() && !LargerEyeFits() && !MayPrepareEye() && !OneEyeAtSize(),
              "a maker refusal has its own cause even when no larger map fits");
        builds.Rest();
        for (int i = 0; i < 20; ++i) {
            ChoosePictureForm(PictureForm::OneEye);  // repeating the saved choice is not another request
            TellCardRoom(5000, false, tick += 4000);
            builds.For(unsupported, tick, log);  // even a late submission cannot start another allocation
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        Check(attempts == expected && failed() && OneEyeShort() && RoomToHave() == kWindowsPushes &&
              CurrentPictureForm() == PictureForm::OneEye, "no retry or extra reservation until a different choice");
    }
    builds.Forget();
    HearPictureForm(nullptr);
    ChoosePictureForm(PictureForm::Sharp);
    TellCardRoom(5000, false, ++tick);
    ChoosePictureForm(PictureForm::OneEye);
    TellCardRoom(5000, false, ++tick);
    Must(!failed() && LargerEyeFits(), "a new session can use the valid format below");
}

// Player ceilings of 1440 and 1728, and a lower recommendation from the headset. Only
// the fixed buffers are created on WARP. No commands and no real card pressure.
void SmallerPictures(bench::Gpu& gpu) {
    using namespace ds2;
    constexpr auto reserve = kWindowsPushes + kOfOneEye;
    const auto sample = [](std::int64_t mb) { TellCardRoom(mb, false, GetTickCount64() + 1); };
    for (const UINT blocks : {10u, 12u, 5u}) {
        EyeBuilds builds;
        const auto buffer = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 256 * blocks, 144 * blocks, D3D12_RESOURCE_FLAG_NONE,
                                        D3D12_RESOURCE_STATE_COPY_SOURCE);
        const live::Presented shown{gpu.device.Get(), gpu.queue.Get(), buffer.Get(), 0, 0, 0};
        ChoosePictureForm(PictureForm::Sharp), HoldWholeEyes({}), sample(5000);
        ChoosePictureForm(PictureForm::OneEye), sample(reserve - 1);
        Check(OneEyeShort() && !MayPrepareEye(), "a smaller output still needs the full reserve");
        sample(reserve);
        Must(MayPrepareEye() && OneEyeShort(), "only the smaller maker fits");
        for (int i = 0; i < 500 && MayPrepareEye() && !OneEyeAtSize(); ++i) {
            builds.Warm(shown, {});
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            sample(reserve);
        }
        Check(OneEyeAtSize() && !LargerEyeFits() && !one_eye::HasPictures(),
              "the smaller maker can prepare before a larger map fits");
        HoldWholeEyes({false, false, true, true});
        sample(reserve - 1);
        Check(OneEyeShort() && RoomToHave() == kRoomToBegin + kOfOneEye,
              "neither a guide nor a smaller allocation earns the measured 2016 credit");
        sample(reserve);
        Check(OneEyeAtSize(), "a fresh reading covers motion at the requested size");
        EyeUsed(GetTickCount64());
        HoldWholeEyes({});
        sample(1200);
        Check(OneEyeAtSize() && !MayPrepareEye() && !LargerEyeFits(),
              "a guide loss keeps the smaller resident reconstruction");
        sample(kRoomToStay - 1);
        builds.Rest();
        sample(reserve);
        Check(!MayPrepareEye() && OneEyeShort() && CurrentPictureForm() == PictureForm::OneEye,
              "real pressure still stops the smaller reconstruction without changing preference");
    }
    ChoosePictureForm(PictureForm::Sharp), sample(5000);
}

// Small, deliberately not a block size. The normal For() path is admitted first, never Warm().
// A paired history can make the next view possible without allocating any new motion yet.
void FirstUseAfterAdmission(bench::Gpu& gpu) {
    using namespace ds2;
    Game game(gpu);
    EyeBuilds builds;
    auto& guides = GamePairGuides();
    guides.Want(true);
    guides.WantMiddle(true);
    HoldWholeEyes({});
    ChoosePictureForm(PictureForm::Sharp);
    TellCardRoom(5000, false, GetTickCount64());
    ChoosePictureForm(PictureForm::OneEye);
    TellCardRoom(5000, false, GetTickCount64());
    Must(LargerEyeFits(), "the normal path was admitted before construction");
    std::uint64_t draw = 0;
    const auto fill = [&](bool paired) {
        Must(game.Draw(++draw, {true, paired}, true, paired), "a new tracked pair or single view");
        render::FrameRing::Held held;
        const EyeBuilds::Log log{};
        const auto make = builds.For(game.Shown(), draw, log);
        Must(make(gpu.list.Get(), game.shown.Get(), game.to.Get(), held), "game pair delivered");
        gpu.Finish();
    };
    for (int i = 0; i < 1000 && !builds.made(); ++i) {
        fill(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    Must(builds.made() == 1 && one_eye::HasPictures(), "a real paired guide has become history");
    const auto sampled = GetTickCount64();
    HoldWholeEyes({true, true, true, one_eye::HasPictures()});
    TellCardRoom(5000, false, sampled);
    const auto pending = [] { return WholeEyesReport().find("\"rebuild_mb\": 730") != std::string::npos; };
    Check(pending() && RoomToHave() == kRoomToBegin - kHeldByDlss - kHeldByUs + kOfOneEye,
          "a guide is not a first reconstruction, including sizes outside early preparation");
    fill(false);
    Must(builds.made() == 2, "one view has now been reconstructed");
    const auto fresh = GetTickCount64() + 1;
    TellCardRoom(5000, false, fresh, sampled);
    Check(pending(), "a sample begun before motion was allocated cannot cover it");
    TellCardRoom(5000, false, fresh);
    Check(WholeEyesReport().find("\"rebuild_mb\": 0") != std::string::npos, "the fresh sample settles the reserve");

    // The previous output was measured. Only that maker fits in the rest of the larger map.
    const auto stop = fresh + 10 + WholeRoom::kShortFor;
    TellCardRoom(894, false, fresh + 10);
    TellCardRoom(894, false, stop);
    TellCardRoom(kWindowsPushes, false, stop + 100);
    Must(OneEyeAtSize() && !LargerEyeFits() && !MayPrepareEye(), "only the resident eye can resume");
    fill(true);
    Check(builds.made() == 3 && one_eye::HasPictures(), "the original maker still works at the reserve");

    // A valid D3D12 texture, deliberately too narrow for EyeBuild::Create. An attempt to
    // rebuild it would reject the entire request. Never submit a command with this output.
    const auto narrow = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kShown - 4, kShown, D3D12_RESOURCE_FLAG_NONE,
                                    D3D12_RESOURCE_STATE_COPY_SOURCE);
    const live::Presented resized{gpu.device.Get(), gpu.queue.Get(), narrow.Get(), 0, 0, 0};
    builds.For(resized, ++draw, {});
    const bool retired = !one_eye::HasPictures() && OneEyeShort() && !OneEyeAtSize() && !MayPrepareEye();
    // An already scheduled single view could still reach For after that first change.
    builds.For(resized, ++draw, {});
    for (int i = 0; i < 20 && !EyeBuildFailed(); ++i) {
        builds.Rest();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    Check(retired && !EyeBuildFailed(), "a resized output loses credit immediately without starting a replacement");
    HoldWholeEyes({true, true, true, false});
    TellCardRoom(5000, false, stop + 200);
    Check(pending() && OneEyeShort() && !MayPrepareEye(), "replacement waits for the full reserve and the existing cooldown");
    TellCardRoom(5000, false, stop + WholeRoom::kRests);
    TellCardRoom(5000, false, stop + WholeRoom::kRests + WholeRoom::kLasts);
    Check(LargerEyeFits() && !EyeBuildFailed(), "the request survives a change of size");
    builds.Forget();
    guides.Forget();
    HoldWholeEyes({});
    ChoosePictureForm(PictureForm::Sharp);
    TellCardRoom(5000, false, fresh);
}

// The larger map has stopped. Resume single views with exactly the reserve free, without changing input or output sizes.
// In the second run one consumer holds the first reconstructed pair all the way across the change.
bool ReuseMotion(bench::Gpu& gpu, bool keep) {
    using namespace ds2;
    Game game(gpu);
    EyeBuilds builds;
    auto& guides = GamePairGuides();
    guides.Want(true);
    guides.WantMiddle(true);
    HoldWholeEyes({});
    ChoosePictureForm(PictureForm::Sharp);
    TellCardRoom(5000, false, GetTickCount64());
    ChoosePictureForm(PictureForm::OneEye);
    TellCardRoom(5000, false, GetTickCount64());
    Must(LargerEyeFits(), "room for the larger map before the menu");
    std::uint64_t draw = 0;
    const auto fill = [&](std::array<bool, 2> eyes, bool dense) {
        Must(game.Draw(++draw, eyes, dense, eyes[0] && eyes[1]), "a tracked pair or single view");
        guides.Hurry(CardTight());  // as at the end of OnEvaluate
        render::FrameRing::Held held;
        const EyeBuilds::Log log{};
        const auto make = builds.For(game.Shown(), draw, log);
        Must(make(gpu.list.Get(), game.shown.Get(), game.to.Get(), held), "game pair delivered");
        gpu.Finish();
    };
    for (int i = 0; i < 1000 && !builds.made(); ++i) {
        fill({true, true}, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    Must(builds.made() && one_eye::HasPictures(), "tracked history before single views");
    std::array<ID3D12Resource*, 36> depths{};
    std::size_t count = 0;
    std::shared_ptr<const PairGuide> slow;
    std::uint64_t first = 0;
    bool recycled = false;
    const auto singles = [&](bool dense) {
        for (int i = 0; i < 12; ++i) {
            fill({i % 2 == 0, i % 2 != 0}, dense);
            const auto whole = guides.Find(draw);
            Must(whole && whole != guides.Written(draw) && whole->motion.depth && (whole->middle.width > 0) == dense,
                 "a reconstructed view at the expected size");
            auto* depth = whole->motion.depth.Get();
            if (std::ranges::find(depths, depth) == depths.end()) depths[count++] = depth;
            if (keep && dense && !i) slow = whole, first = draw;
            if (slow && draw != first)
                Must(slow->draw == first && slow->motion.depth.Get() == depths[0] && depth != depths[0],
                     "a slow reader keeps the same pair and its own motion");
            if (keep && !dense && !slow && depth == depths[0]) recycled = true;
            // The headset can ask for all three published pictures after the newest is sent.
            if (i >= static_cast<int>(render::FrameRing::kRecent) - 1) {
                for (std::size_t back = 0; back < render::FrameRing::kRecent; ++back) {
                    const auto recent = guides.Find(draw - back);
                    Must(recent && recent->draw == draw - back && recent != guides.Written(draw - back),
                         "all recent published pictures still have their reconstructed guides");
                }
            }
        }
    };
    singles(true);
    const auto before = count;
    const auto fresh = GetTickCount64() + 1;
    HoldWholeEyes({true, true, true, true});
    TellCardRoom(5000, false, fresh);
    const auto stop = fresh + 10 + WholeRoom::kShortFor;
    TellCardRoom(894, false, fresh + 10);
    TellCardRoom(894, false, stop);
    TellCardRoom(kWindowsPushes, false, stop + 100);
    Must(CardTight() && OneEyeAtSize() && !LargerEyeFits() && !MayPrepareEye(), "only reuse at the reserve");
    for (int i = 0; i < 4; ++i) fill({true, true}, false);
    Must(guides.Find(draw) && guides.Find(draw) == guides.Written(draw), "ordinary pairs use the game's complete motion");
    singles(false);
    const auto after = count;
    if (keep) {
        slow.reset();
        singles(false);
        Check(recycled, "once the slow reader lets go the same depth can be written again");
    }
    // OwnFrames may hold just the picture until the copy finishes. Start the fifth draw
    // before that reader looks up the oldest of four consecutive reconstructed pairs.
    render::RingPicture delayed;
    delayed.head.draw_id = draw - render::FrameRing::kRecent;
    const auto id = delayed.head.draw_id;
    Must(guides.Find(id) && guides.Find(id) != guides.Written(id), "the fourth pair still has both eyes before the next draw");
    Must(game.Draw(++draw, {true, false}, false), "the next draw can reuse the oldest motion slot");
    const auto raw = guides.Written(id), late = guides.Find(id);
    Must(raw && raw->turn && raw->turn->drawn[0] != raw->turn->drawn[1], "the single view is still in the game's history");
    Check(!late || late != raw, "a late lookup never uses a single view as the motion of both eyes");
    std::printf("distinct motion depths, %s: %zu -> %zu, %zu after release\n", keep ? "slow reader" : "no reader", before, after, count);
    Check(!builds.skipped() && !EyeBuildFailed() && one_eye::HasPictures() && OneEyeAtSize(),
          "no dropped picture or lost reconstruction after the change");
    builds.Forget();
    guides.Forget();
    guides.Hurry(false);
    HoldWholeEyes({});
    ChoosePictureForm(PictureForm::Sharp);
    TellCardRoom(5000, false, stop + 1000);
    return count == before;
}

void ResidentMotionAfterMap(bench::Gpu& gpu) {
    const bool alone = ReuseMotion(gpu, false);
    const bool held = ReuseMotion(gpu, true);
    Check(alone, "the resumed single views need no new motion slot at the reserve");
    Check(held, "a slow reader does not cost a second spare slot when the larger map stops");
}

void EachPairHasBoth(bench::Gpu& gpu) {
    auto& guides = ds2::GamePairGuides();
    guides.Want(true);
    guides.WantMiddle(true);
    Game game(gpu);
    ds2::EyeBuilds builds;
    const ds2::EyeBuilds::Log log = [](const std::string& line) { std::printf("%s\n", line.c_str()); };
    std::uint64_t draw = 0;
    std::deque<render::FrameRing::Held> flying;                          // pairs that the card still makes
    std::deque<std::shared_ptr<const ds2::PairGuide>> view;              // the two that the frames in between are made of
    std::deque<std::array<ID3D12Resource*, 2>> read;                     // and what those read
    std::shared_ptr<const ds2::PairGuide> slow;  // that the card reads for longer than the places last
    bench::ComPtr<ID3D12Resource> lent;
    const auto pair = [&](std::array<bool, 2> drawn, bool dense) {
        ++draw;
        Must(game.Draw(draw, drawn, dense), "there is a place for the pair");
        for (const auto& guide : view)  // nothing that is on view was written again
            Must(guide->middle.width == 0 || (guide->middle.has[0] && guide->middle.has[1]), "a pair on view keeps its detail");
        render::FrameRing::Held held;
        if (!builds.made()) {
            // A presented pair can have no guide yet. Copying it does not seed the other eye.
            const auto missing = builds.For(game.Shown(), draw + 1000000, log);
            Must(missing(gpu.list.Get(), game.shown.Get(), game.to.Get(), held), "an untracked pair can still be shown");
            gpu.Finish();
            Must(!ds2::one_eye::HasPictures(), "no single view before a pair with history");
        }
        const auto fill = builds.For(game.Shown(), draw, log);
        Must(builds.made() || !ds2::one_eye::HasPictures(), "a fill that has not run cannot promise the other eye");
        const bool made = fill(gpu.list.Get(), game.shown.Get(), game.to.Get(), held);
        gpu.Finish();
        if (!made) return false;
        const auto whole = guides.Find(draw);
        Must(whole && whole->draw == draw, "the pair is found");
        const auto& middle = whole->middle;
        const std::array<ID3D12Resource*, 2> stops{middle.stops[0].Get(), middle.stops[1].Get()};
        if (dense) Must(middle.place == kParts && middle.ebb == 0, "each where the headset is shown it");
        if (dense) Must(middle.width == 192 && middle.has[0] && middle.has[1] && stops[0] && stops[1] && stops[0] != stops[1], "with the detail of both eyes");
        else Must(!middle.width && !middle.has[0] && !middle.has[1], "and none in a form without it");
        if (dense) {
            for (const auto& old : read) for (auto* const one : stops) Must(std::ranges::find(old, one) == old.end(), "in room that no pair on view reads");
            if (slow) for (auto* const one : stops) Must(one != slow->middle.stops[0].Get() && one != slow->middle.stops[1].Get(), "nor one that is read for long");
            if (drawn[0] != drawn[1]) lent = middle.stops[drawn[0] ? 1 : 0];
        }
        read.push_back(dense ? stops : std::array<ID3D12Resource*, 2>{});
        view.push_back(whole);
        flying.push_back(std::move(held));
        // The headset shows the two before the newest one, and the card is a pair behind.
        if (view.size() > 3) view.pop_front(), read.pop_front();
        if (flying.size() > 2) flying.pop_front();
        return true;
    };
    constexpr std::array kBoth{true, true}, kLeft{true, false}, kRight{false, true};
    for (int i = 0; i < 1000 && !builds.made(); ++i) pair(kBoth, true), std::this_thread::sleep_for(std::chrono::milliseconds(10));  // until then the picture goes as it is
    Must(builds.made() > 0, "the maker is ready");
    Check(ds2::one_eye::HasPictures(), "the first recorded pair releases single views immediately");
    for (int i = 0; i < 40; ++i) Must(pair(i % 2 ? kRight : kLeft, true), "one eye in turn");
    Check(true, "with one eye in turn every pair has the detail of both, and there is always a place for the next");
    {
        render::FrameRing::Held held;
        const auto missing = builds.For(game.Shown(), draw + 1000000, log);
        Must(missing(gpu.list.Get(), game.shown.Get(), game.to.Get(), held), "a complete pair with no guide is still copied");
        gpu.Finish();
        Check(!ds2::one_eye::HasPictures(), "a restart invalidates the other eye even after a long run");
    }
    Must(pair(kBoth, true) && ds2::one_eye::HasPictures(), "one tracked pair restores it immediately");
    slow = view.back();
    for (int i = 0; i < 20; ++i) Must(pair(i % 2 ? kRight : kLeft, true), "one eye in turn beside it");
    slow.reset();
    Check(true, "and one that is read for long keeps what both eyes have");
    for (int i = 0; i < 40; ++i) Must(pair(i % 9 < 4 ? kBoth : i % 2 ? kRight : kLeft, true), "an arm in view, to and fro");
    Check(true, "also while an arm comes into view and goes again");
    Check(lent && Holders(lent.Get()) > 1, "what the made eye got is held");
    // A long walk with both eyes. What the game wrote stands then, and nothing new is made. The headset, the ring and the card hold four of them.
    std::deque<std::shared_ptr<const ds2::PairGuide>> live(view.begin(), view.end());
    view.clear(), read.clear(), flying.clear();
    for (int i = 0; i < 20; ++i) {
        Must(game.Draw(++draw, kBoth, true, i > 0), "there is a place for each pair of a long walk");
        render::FrameRing::Held held;
        Must(builds.For(game.Shown(), draw, log)(gpu.list.Get(), game.shown.Get(), game.to.Get(), held), "which goes to the headset");
        gpu.Finish();
        live.push_back(guides.Find(draw));
        Must(live.back() && live.back()->draw == draw && live.back()->middle.has[0] && live.back()->middle.has[1], "with the detail of both");
        if (live.size() > 4) live.pop_front();
    }
    Check(true, "a long walk with both eyes finds a place for each pair");
    live.clear();
    for (int i = 0; i < 330; ++i) Must(pair(i % 2 ? kRight : kLeft, false), "one eye without a larger DLSS");
    Check(Holders(lent.Get()) == 1, "ten seconds after the form has gone its room goes back to the card");
    Must(pair(kLeft, true) && pair(kRight, true), "and back");
    Check(true, "and it comes again when it is wanted");
    view.clear(), flying.clear();
    builds.Forget();
    Check(!ds2::one_eye::HasPictures(), "no history belongs to the next session");
    guides.Forget();
}

// Another thread asks for a pair just then. With one eye a pair without a place is not shown at all (3 of 13358 in his sessions of 25 December).
void AReaderCostsNoPlace(bench::Gpu& gpu) {
    Game game(gpu);
    auto& guides = ds2::GamePairGuides();
    const auto before = guides.refused();
    std::atomic<bool> ends = false;
    std::thread reader([&] { while (!ends) guides.Find(1), guides.middle(); });
    for (std::uint64_t draw = 1; draw <= 5000; ++draw) guides.Place(game.vectors.Get(), {kDrawn, kDrawn, kDrawn}, draw, true);
    ends = true;
    reader.join();
    Check(guides.refused() == before, "a reader on another thread costs one eye no pair");
    guides.Forget();
}

}  // namespace

int main() {
    bench::Gpu gpu;
    CannotBuild(gpu);
    SmallerPictures(gpu);
    FirstUseAfterAdmission(gpu);
    ResidentMotionAfterMap(gpu);
    EachPairHasBoth(gpu);
    AReaderCostsNoPlace(gpu);
    return 0;
}
