// The bench of #134 rehearsed in software, with a stand-in for DLSS: does each queue wait for what it needs, would a wrong picture
// be noticed, and does it stop in time? What DLSS itself does, only the real card says.
#include <cstdio>
#include <cstdlib>
#include <future>
#include <string>

#include "stages.h"
#include "stand_in.h"

using namespace queues;

namespace {

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}

void Say(const std::string& line) { std::printf("  %s\n", line.c_str()); }

void Numbers() {
    Check(Median({}) == 0 && Median({3, 1, 2}) == 2 && Median({4, 1, 2, 3}) == 2.5, "the middle value");
    const Picture one{2, 1, {5u | 7u << 11 | 9u << 22, 1}};
    Picture other = one;
    Check(Compare(one, other).pixels == 0 && Compare(one, other).largest == 0, "a picture is the same as itself");
    other.pixels[0] = 6u | 4u << 11 | 9u << 22;
    Check(Compare(one, other).pixels == 1 && Compare(one, other).largest == 3, "one pixel, three steps in its green");
    Check(Compare(one, Picture{1, 2, one.pixels}).pixels == 2, "another shape is another picture");
    Check(Colours(one) == 2 && Colours({2, 1, {0, 0}}) == 1, "a blank picture has one colour");
    // A clock that slows by 1 each run: the drift is in A and B alike, the saving is not touched by it.
    const Saved saved = Compare(std::vector<Round>{{100, 91, 92, 103}, {104, 95, 96, 107}, {108, 97, 98, 111}});
    Check(saved.middle == 10 && saved.least == 10 && saved.most == 12 && saved.a == 105.5, "what is saved, whatever the clock does");
}

ComPtr<IDXGIAdapter> Software() {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "software Direct3D 12");
    return adapter;
}

const Shape kSmall{{96, 80, 120, 100}, 160, 96, 500};

// One queue is held back; the other must not run ahead of what it needs, and must not wait for what it does not.
void Order(Card& card) {
    StandIn stand_in(card);
    Bench bench(card, stand_in, kSmall);
    Plan plan{Way::Beside, 2, Drawing::Mixed, 2, 1};
    bench.Run(plan);  // makes the features, which waits for the card
    ComPtr<ID3D12Fence> gate;
    Check(SUCCEEDED(card.device()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))), "a gate");
    const auto held = [&](Lane& lane, UINT64 number, const auto& look) {
        const UINT64 direct = bench.direct().sent(), compute = bench.compute().sent();
        lane.queue()->Wait(gate.Get(), number);
        auto run = std::async(std::launch::async, [&] { return bench.Run(plan); });
        const auto there = [&] { return look(bench.direct().done() - direct, bench.compute().done() - compute); };
        for (int i = 0; i < 2000 && !there(); ++i) Sleep(10);  // software draws at its own pace
        const bool early = run.wait_for(std::chrono::milliseconds(1500)) == std::future_status::ready;
        const bool good = there();  // and it got no further
        std::printf("  drawing queue %llu, compute queue %llu\n", bench.direct().done() - direct, bench.compute().done() - compute);
        gate->Signal(number);
        run.get();
        return !early && good;
    };
    Check(held(bench.direct(), 1, [](UINT64 direct, UINT64 compute) { return direct == 0 && compute == 0; }),
          "beside: no DLSS before its pictures are drawn");
    Check(held(bench.compute(), 2, [](UINT64 direct, UINT64 compute) { return direct == 2 && compute == 0; }),
          "beside: the drawing goes on without DLSS, and the frame is not done before it");
    plan.way = Way::Split;
    bench.Run(plan);
    Check(held(bench.compute(), 3, [](UINT64 direct, UINT64 compute) { return direct == 3 && compute == 0; }),
          "split: the drawing queue does its own eye, and the frame waits for the other");
}

// DLSS that says no in its second frame, with the first still on the card.
class Refuses final : public Upscaler {
public:
    std::unique_ptr<Feature> Make(ID3D12GraphicsCommandList*, const Sizes&) override { return std::make_unique<Once>(); }

private:
    struct Once final : Feature {
        void Run(ID3D12GraphicsCommandList*, const Inputs&, ID3D12Resource*) override { Must(!ran++, "the second frame"); }
        int ran = 0;
    };
};

void Refusal(Card& card) {
    Refuses refuses;
    std::string why;
    try {
        Bench bench(card, refuses, kSmall);
        bench.Run({Way::Beside, 2, Drawing::Pixels, 40, 4});
    } catch (const std::exception& error) {
        why = error.what();
    }
    Check(why == "failed: the second frame" && SUCCEEDED(card.device()->GetDeviceRemovedReason()),
          "a refusal ends it in order: nothing is taken from under the card");
}

void Questions(Card& card) {
    StandIn stand_in(card);
    Bench bench(card, stand_in, kSmall);
    Wanted wanted;
    wanted.units = 2;
    wanted.frames = 8;
    wanted.rounds = 1;
    Answers answers = Ask(bench, wanted, Say);
    Check(answers.whole && answers.colours > 1000 && answers.same(), "both queues make the same picture, and it is not blank");
    Check(answers.again.pixels == 0 && answers.compute.pixels == 0 && answers.beside.pixels == 0, "to the last pixel");
    Check(answers.alone_direct > 0 && answers.alone_compute > 0 && answers.split.a > 0 && answers.split.b > 0, "every way has a time");
    Check(answers.drawings.size() == 3, "all three kinds of drawing were asked");
    for (const auto& drawing : answers.drawings)
        Check(drawing.drawing_alone > 0 && drawing.drawing_beside > 0 && drawing.saved.a > 0 && drawing.saved.b > 0,
              (std::string("beside drawing, times for each way: ") + Name(drawing.drawing)).c_str());
    for (const Time& time : bench.Run({Way::After, 2, Drawing::Mixed, 2, 3}).times)
        Check(time.drawing > 0 && time.dlss > 0 && time.whole >= time.drawing + time.dlss,
              "on one queue a frame holds its drawing and its DLSS, one after the other");

    stand_in.blemish = true;
    wanted.beside = false;
    answers = Ask(bench, wanted, Say);
    Check(!answers.same() && answers.again.pixels == 0 && answers.compute.pixels == wanted.eyes && answers.beside.pixels == wanted.eyes,
          "one wrong pixel an eye on the compute queue is noticed");
    stand_in.blemish = false;

    // The stand-in keeps what it made: a picture that forgot the frames before would not tell whether DLSS's memory works.
    const auto three = bench.Run({Way::After, 1, Drawing::Mixed, 0, 3, true}).pictures;
    const auto eight = bench.Run({Way::After, 1, Drawing::Mixed, 0, 8, true}).pictures;
    Check(Compare(three[0], eight[0]).pixels > three[0].pixels.size() / 2, "another number of frames makes another picture");

    Check(bench.Units(Drawing::Pixels, 1) == 2, "never less than two units of drawing");
    bench.StopAt(Bench::Clock::now());
    answers = Ask(bench, wanted, Say);
    Check(!answers.whole && !answers.same(), "it stops when its time is over, and does not call that a good answer");
}

}  // namespace

int main() {
    try {
        Numbers();
        Card card(Software().Get());
        Order(card);
        Refusal(card);
        Questions(card);
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        std::fflush(stdout);
        std::_Exit(1);
    }
}
