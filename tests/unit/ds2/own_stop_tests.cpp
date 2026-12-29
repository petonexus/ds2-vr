// The headset's thread stands still for longer than the game needs for a pair, as in his session of 23 December 2026 (13:27 of the
// recording: sixty times in five seconds, 29 to 79 ms inside xrEndFrame, while the game went on). Every pair of that time still leads
// to the next, so the made pictures go on at once. Software D3D12.
#include "ds2/own_body.h"
#include "ds2/own_frames.h"
#include "ds2/pair_guides.h"
#include "ds2/qpc.h"

#include <string>
#include <vector>

#include "../render/region_bench.h"

namespace {

using bench::Check;
using bench::Must;
constexpr UINT kEye = 64, kHeight = 64;
constexpr double kRefresh = 1000 / 90., kPair = 3 * kRefresh;  // ms
constexpr auto kRead = render::kEyeInputState;

struct Road {
    Road() {
        ds2::GamePairGuides().Forget();  // the road before may have drawn more pairs: its high numbers would outlast the new ones
        vectors = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kRead);
        depth = gpu.Texture(DXGI_FORMAT_R32G8X24_TYPELESS, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, kRead);
        buffer = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2 * kEye, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        std::string why;
        ring = render::FrameRing::Create(gpu.device.Get(), gpu.queue.Get(), why, true);
        own = ds2::OwnFrames::Open(gpu.device.Get(), counts, [](const std::string& line) { std::printf("  %s\n", line.c_str()); }, why);
        blit = render::SbsBlit::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kEye, kHeight, why);
        if (own) work = render::GpuWork::Create(gpu.device.Get(), own->queue(), why);
        Must(ring && blit && work, why.c_str());
    }
    // The game's next pair, which the card finishes at once. `snap`: degrees that a snap turn brought with it.
    void Pair(float snap = 0) {
        const render::EyePlace right{kEye, kEye, kHeight};
        std::string why;
        auto* const eye = render::EyeInput(vectors.Get(), right, why);
        decima::sky::Transfer way{};
        for (std::size_t at = 0; at < 2; ++at) {
            // From texel to texel, for an eye that sees 45 degrees to each side of its middle.
            const float c = std::cos(snap / 57.29578f), s = std::sin(snap / 57.29578f), half = kEye / 2;
            const std::array<float, 12> rows{c - s, 0, 2 * half * s, 0, -s, 1, half * (s + c - 1), 0, -s / half, 0, s + c, 0};
            std::copy(rows.begin(), rows.end(), way.rows.begin() + at * 12);
            way.views[at] = {{-1, 1, -1, 1}, {-1, 1, -1, 1}, .05f};
        }
        way.serial = static_cast<std::uint32_t>(++drawn);
        const auto* const kept = ds2::GamePairGuides().Place(vectors.Get(), right, drawn);
        Must(eye && kept && render::SkyMotion(gpu.list.Get(), right, {eye, vectors.Get(), kRead}, depth.Get(), kRead, {way.rows, way.closer, way.serial}, true, why, kept),
             "the motion of both eyes is there");
        ds2::GamePairGuides().Keep(way, drawn);
        gpu.Finish();
        core::PictureHead head(drawn);
        head.draw_id = drawn;
        head.draw_qpc = static_cast<std::int64_t>((1000 + static_cast<double>(drawn) * kPair) * static_cast<double>(ds2::QpcFrequency()) / 1000);
        Must(ring->Push(buffer.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, drawn, head.draw_qpc, false, head), "the ring takes it");
        gpu.Wait();
    }
    // One refresh of the headset. True: it shows a made picture.
    bool Refresh(double passed = kRefresh) {
        const auto shown = own->Newest(*ring, [&](const render::RingPicture& picture) {
            found.push_back(picture.id);
            ds2::OwnFrames::Head head{};
            for (std::size_t eye = 0; eye < 2; ++eye) head.poses[eye].orientation.w = 1, head.fov[eye] = {-.8f, .8f, .8f, -.8f};
            head.epoch = 1;
            return std::optional(head);
        });
        if (!shown) return false;
        bool made = false;
        std::string why;
        own->Look(look.value_or(std::array<XrPosef, 2>{}), look.has_value());
        const auto part = own->Between(*shown);
        Must(work->Run([&](ID3D12GraphicsCommandList* list) { made = own->Record(list, *blit, part) != nullptr; }, why), why.c_str());
        display += passed;
        own->Seen(shown.get(), static_cast<std::int64_t>(display * 1e6), static_cast<std::int64_t>(kRefresh * 1e6));
        own->Submitted(*work, shown, {});
        return made;
    }

    bench::Gpu gpu;
    bench::ComPtr<ID3D12Resource> vectors, depth, buffer;
    ds2::OwnFrameCounts counts;
    std::unique_ptr<render::FrameRing> ring;
    std::unique_ptr<ds2::OwnFrames> own;
    std::unique_ptr<render::SbsBlit> blit;
    std::unique_ptr<render::GpuWork> work;
    std::vector<std::uint64_t> found;  // the pairs that had their turn, in order
    std::uint64_t drawn = 0;
    double display = 5000;
    std::optional<std::array<XrPosef, 2>> look;  // where the headset has the eyes by now. They were at the origin for every pair
};

// The game draws `pairs` of them while the headset's thread stands still. Returns how many of the next refreshes have a made picture.
int Stop(Road& road, int pairs) {
    int first = 0;
    for (int i = 0; i < 400 && first < 8; ++i) {  // the first pipelines are made on a thread of their own
        road.Pair();
        for (int refresh = 0; refresh < 3; ++refresh) first += road.Refresh();
        if (!first) Sleep(10);
    }
    Must(first >= 8, "pictures are made before the stop");
    road.counts.gaps = 0;
    for (int i = 0; i < pairs; ++i) road.Pair();
    int made = road.Refresh(pairs * kPair);
    for (int i = 0; i < 2; ++i) {
        road.Pair();
        for (int refresh = 0; refresh < 3; ++refresh) made += road.Refresh();
    }
    std::printf("  %d pairs in the stop: %llu lost (%llu without a head, %llu without motion), then %d of 7 refreshes with a made picture\n", pairs,
                static_cast<unsigned long long>(road.counts.gaps.load()), static_cast<unsigned long long>(road.counts.no_head.load()),
                static_cast<unsigned long long>(road.counts.no_motion.load()), made);
    road.work->Wait();
    return made;
}

bool InOrder(const std::vector<std::uint64_t>& found) {
    for (std::size_t i = 0; i < found.size(); ++i)
        if (found[i] != i + 1) return false;
    return found.size() > 8;
}

// The game draws nothing for eight refreshes, after a pair like the others or after one with a snap turn of 15 degrees.
void Waits() {
    for (const float snap : {0.f, 15.f}) {
        Road road;
        Stop(road, 1);
        const auto gaps = road.counts.gaps.load();
        road.Pair(snap);
        for (int i = 0; i < 3; ++i) road.Refresh();
        const auto beyond = road.counts.beyond.load(), stood = road.counts.stood.load();
        for (int i = 0; i < 8; ++i) road.Refresh();
        const auto went = road.counts.beyond - beyond, stands = road.counts.stood - stood;
        std::printf("  a wait of 8 refreshes after a turn of %.0f degrees: %llu past the pair, %llu of them the same again\n", snap,
                    static_cast<unsigned long long>(went), static_cast<unsigned long long>(stands));
        Check(road.counts.gaps == gaps, "the pair leads on from the one before it");
        if (snap) Check(!went, "nothing turns on past a snap");
        else Check(went >= 6 && went - stands <= 2, "the world goes on for a refresh, and the picture that then stands is not made again and again");
        road.work->Wait();
    }
}

// The head stands, leans 2 cm to the right and is lost: how many of six refreshes have a made picture, and from where the eyes see it.
void Leans() {
    Road road;
    Stop(road, 1);
    const auto six = [&](std::optional<float> right) {
        road.look.reset();
        if (right) road.look = std::array{XrPosef{{0, 0, 0, 1}, {*right, 0, 0}}, XrPosef{{0, 0, 0, 1}, {*right, 0, 0}}};
        int made = 0;
        for (int i = 0; i < 2; ++i) {
            road.Pair();
            for (int refresh = 0; refresh < 3; ++refresh) made += road.Refresh();
        }
        return made;
    };
    const auto eyes = [&](float part) { return road.own->EyesAt(part, {XrPosef{{0, 0, 0, 1}, {}}, XrPosef{{0, 0, 0, 1}, {}}}); };
    const int unknown = six({}), stands = six(.002f), leans = six(.02f);
    std::printf("  of 6 refreshes with a made picture: %d with no place, %d standing, %d leaning\n", unknown, stands, leans);
    Check(unknown < 6 && stands < 6, "a pair's own picture is shown to a head that stands or is not known");
    Check(leans == 6, "and every refresh is made for one that leans");
    Check(std::abs(eyes(1)[1].position.x - .02f) < 1e-6f && std::abs(eyes(.5f)[0].position.x - .02f) < 1e-6f, "from where the eyes are by now");
    std::atomic<double> off = 0;
    ds2::OwnFrames::place = &off;
    Check(eyes(1)[1].position.x == 0 && six(.02f) < 6, "unless it is turned off");
    ds2::OwnFrames::place.Turn(true);
    Check(std::abs(eyes(1)[1].position.x - .02f) < 1e-6f && six(.02f) == 6, "the panel turns it on at once, whatever the number says");
    ds2::OwnFrames::place.Turn(false);
    Check(eyes(1)[1].position.x == 0, "and off again");
    ds2::OwnFrames::place = nullptr;
    road.work->Wait();
}

// His right hand turned and his head leaned since the pair before. In a scene seen all around him neither his body nor his hands are there.
void HisOwn() {
    const auto head = [](float right) {
        ds2::OwnFrames::Head at{};
        for (auto& eye : at.poses) eye = {{0, 0, 0, 1}, {right, 0, 0}};
        at.grips[1] = core::Pose{{0, std::sin(5 * right), 0, std::cos(5 * right)}, {.2f, -.3f, -.4f}};
        return at;
    };
    const auto before = head(0), now = head(.02f);
    const auto body = [&](std::uint64_t lease, bool along, bool hands) { return ds2::BodyOfPair(now, before, 1, lease, along, hands); };
    const auto none = [](const render::WarpBody& of) {
        return of.up == std::array<float, 3>{} && of.chest == std::array<float, 3>{} && of.hands[1] == std::array<float, 3>{} && of.hands_turn[1] == std::array<float, 3>{};
    };
    const auto his = body(7, true, true);
    Check(his.up[1] == 1 && his.chest[1] < 0 && std::abs(his.came[0] - .02f) < 1e-6f, "his body is under his eyes, and came along");
    Check(std::abs(his.hands_turn[1][1]) > .1f && his.hands_turn[0] == std::array<float, 3>{}, "the hand that turned has its turn, the one that is not seen has none");
    const auto hand = body(7, false, true);
    Check(hand.up == std::array<float, 3>{} && hand.hands_turn[1] == his.hands_turn[1], "a hand is known without the body");
    Check(none(body(7, false, false)), "nothing is told of him with both turned off");
    Check(none(body(ds2::SceneHead::kLease, true, true)), "in a scene whoever stands near is not him");
}

}  // namespace

int main() {
    HisOwn();
    Waits();
    Leans();
    {
        Road road;
        for (int i = 0; i < 3; ++i) road.Pair();
        road.Refresh();
        Check(road.found == std::vector<std::uint64_t>{3}, "a headset that opens begins with the newest picture, not with older ones");
    }
    {
        Road road;
        const int made = Stop(road, 1);
        Check(made >= 4 && !road.counts.gaps && InOrder(road.found), "a game and a headset that keep their pace miss nothing");
    }
    for (const int pairs : {2, 3}) {
        Road road;
        const int made = Stop(road, pairs);
        Check(!road.counts.gaps && InOrder(road.found), "every pair that came in a stop has its turn, in the order it was drawn");
        Check(made >= 3, "so the made pictures go on, and do not wait for two more pairs");
    }
    {
        Road road;
        Stop(road, 6);
        Check(road.counts.gaps == 1, "after a longer stop the last pairs still lead to each other, with one cut before them");
    }
}
