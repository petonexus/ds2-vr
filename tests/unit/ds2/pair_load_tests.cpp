// Where a pair's time goes: a thread that works and one that waits must read differently, and so must a card that is behind.
#include "ds2/pair_load.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "ds2/qpc.h"

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "pair load: %s\n", why.c_str());
    std::exit(1);
}

double Field(const std::string& report, const std::string& key) {
    const auto at = report.find("\"" + key + "\": ");
    Check(at != std::string::npos, key + " is missing in " + report);
    return std::atof(report.c_str() + at + key.size() + 4);
}

const auto kMs = ds2::QpcFrequency() / 1000;
constexpr std::int64_t kStart = 5'467'084'505'890;  // the counter of a computer that has run for six days

// The clocks of a thread `ms` after the start, of which the processor gave it `worked`. Its constant clock runs at 3 GHz.
ds2::ThreadStamp At(std::int64_t ms, std::int64_t worked, unsigned thread = 7) {
    return {kStart + ms * kMs, static_cast<std::uint64_t>(1 + ms * 3'000'000), static_cast<std::uint64_t>(worked * 3'000'000), thread, 0};
}

// A queue that is held up by a fence stands for a card that still draws the pair.
void ACardThatIsNotDoneIsSeen() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> held;
    const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_DIRECT};
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
              SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
              SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))) &&
              SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&held))),
          "software device");
    const auto done = [&] {  // the queue has come this far
        ComPtr<ID3D12Fence> here;
        Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&here))) && SUCCEEDED(queue->Signal(here.Get(), 1)) &&
                  SUCCEEDED(here->SetEventOnCompletion(1, nullptr)), "the queue tells when it is done");
    };
    static ds2::PairLoad load;
    load.Camera();
    load.Shown(0, queue.Get());
    done();
    load.Camera(), load.Camera();
    Check(Field(load.Json(), "cameras_after_a_pair") == 1 && Field(load.Json(), "card_busy_at_camera") == 0, "done: " + load.Json());
    queue->Wait(held.Get(), 1);
    load.Shown(0, queue.Get());
    load.Camera();
    Check(Field(load.Json(), "cameras_after_a_pair") == 2 && Field(load.Json(), "card_busy_at_camera") == 1, "still busy: " + load.Json());
    held->Signal(1);
    done();
}

}  // namespace

int main() {
    ACardThatIsNotDoneIsSeen();
    ds2::PairLoad working, waiting;
    for (int i = 0; i <= 10; ++i) working.Camera(At(35 * i, 22 * i)), waiting.Camera(At(35 * i, i));
    Check(Field(working.Json(), "pairs") == 10 && Field(waiting.Json(), "pairs") == 10, "ten pairs of eleven cameras: " + working.Json());
    const auto near_to = [](double value, double wanted) { return value > wanted - 11 && value < wanted + 11; };  // each pair rounds
    Check(near_to(Field(working.Json(), "camera_cpu_us"), 220'000), "22 of 35 ms of work in each pair: " + working.Json());
    Check(near_to(Field(waiting.Json(), "camera_cpu_us"), 10'000), "a thread that waits: " + waiting.Json());

    ds2::PairLoad late;
    late.Camera(At(0, 0));
    late.Shown(0, nullptr, 0, 0, kStart + 18 * kMs);
    late.Camera(At(38, 20));
    Check(near_to(Field(late.Json(), "present_to_camera_us"), 20'000), "20 ms from present to camera: " + late.Json());
    late.Shown(1), late.Shown(2), late.Shown(9);
    Check(late.Json().find("\"card_behind\": [1,1,1,1]") != std::string::npos, "one picture for each depth, the deepest together: " + late.Json());

    // Another thread that takes the camera starts anew: its own cycles say nothing about the pair before.
    late.Camera(At(76, 900, 8));
    Check(Field(late.Json(), "camera_thread_moved") == 1 && Field(late.Json(), "pairs") == 1, "a new thread: " + late.Json());
    late.Camera({});  // Windows did not tell: nothing is counted
    Check(Field(late.Json(), "pairs") == 1, "a stamp that failed: " + late.Json());
    const auto real = ds2::ThreadStamp::Now();
    Check(real.at > 0 && real.clock > 0 && real.cycles > 0 && real.thread == GetCurrentThreadId(), "the clocks of Windows");

    // The last pairs one by one, in microseconds from the camera of each.
    ds2::PairLoad each;
    const auto rate = ds2::QpcFrequency(), shown = kStart + 135 * kMs;
    Check(each.Last().number == 0 && each.Last().since == 0, "no pair yet");
    each.Shown(0, nullptr, kStart, kStart + 17 * kMs);
    Check(each.Last().number == 1 && each.Last().since == 0, "the first one has none before it");
    each.Shown(0, nullptr, kStart + 35 * kMs, kStart + 53 * kMs);
    Check(each.Last().number == 2 && std::abs(each.Last().since - .035) < 1e-4, "35 ms from one camera to the next");
    Check(each.Seen(kStart + 53 * kMs, shown / rate * 1'000'000'000 + shown % rate * 1'000'000'000 / rate, 0) == 2, "the pair's number");
    each.Seen(kStart + 53 * kMs, 1, 0);                  // shown again: the first time counts
    each.Finished(kStart + 7 * kMs, kStart + 40 * kMs);  // of no pair
    const auto two = each.Json();
    Check(two.find("draw_qpc") == std::string::npos &&
              each.Json(true).find("\"draw_qpc\": [" + std::to_string(kStart) + "," + std::to_string(kStart + 35 * kMs) + "]") != std::string::npos,
          "only a targeted GPU sample carries the exact camera stamps alongside the same pairs");
    Check(Field(two, "last_pair") == 2 && two.find("\"last_pairs\": [[0,17000,0,0],[35000,18000,0,100000]]") != std::string::npos, "two pairs: " + two);
    each.Finished(kStart, kStart + 28 * kMs);
    each.Finished(kStart, kStart + 60 * kMs);
    Check(each.Json().find("[[0,17000,28000,0]") != std::string::npos, "the card was done with the first after 28 ms: " + each.Json());
    for (int i = 0; i < 200; ++i) each.Shown(0, nullptr, kStart + i * kMs, kStart + (1 + i) * kMs);
    const auto many = each.Json();
    Check(Field(many, "last_pair") == 202 && std::count(many.begin(), many.end(), '[') == 96 + 2, "no more than three seconds of them: " + many);

    ds2::PairLoad skipped;
    for (int i = 1; i <= 6; ++i) skipped.Shown(0, nullptr, kStart + i * 10 * kMs, kStart + (i * 10 + 1) * kMs);
    const auto at = [](int i) { return kStart + (i * 10 + 1) * kMs; };
    Check(skipped.Seen(at(1), 100, 0) == 1 && skipped.Seen(at(3), 120, at(1)) == 3 && skipped.Seen(at(4), 130, at(3)) == 4,
          "pair 2 never reached the display");
    Check(skipped.Seen(at(5), 180, 0) == 5 && skipped.Seen(at(6), 190, at(5)) == 6 && !skipped.Seen(at(7), 200, at(6)),
          "a menu before pair 5, and an unknown pair has no number");
    Check(skipped.Json().find(R"("display_links": {"3": 1, "5": 0})") != std::string::npos,
          "only exceptions to consecutive first displays, zero for a break: " + skipped.Json());

    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    unsigned slow = 0;
    for (unsigned i = 0; i < info.dwNumberOfProcessors; ++i) slow += ds2::SlowCore(i);
    Check(slow < info.dwNumberOfProcessors, "every core was called slow");
    Check(!ds2::SlowCore(1000), "a core that is not there");
    return 0;
}
