// The worst hitches of a session. The road is the one of run S038, where the status counted 51571 intervals and
// only 19 of five display pulses or more. The three longest, of about 387, 370 and 386 ms, came within seven seconds.
#include "ds2/hitch_log.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "ds2/hook_time.h"
#include "ds2/pair_intervals.h"
#include "ds2/qpc.h"

namespace {

std::atomic<unsigned> g_allocations{0};

void Check(bool ok, const std::string& why) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", why.c_str());
        std::exit(1);
    }
    std::printf("ok: %s\n", why.c_str());
}

std::int64_t Ticks(double ms) { return static_cast<std::int64_t>(ms * static_cast<double>(ds2::QpcFrequency()) / 1000); }

std::vector<double> All(const std::string& report, const std::string& key) {
    std::vector<double> out;
    const auto name = "\"" + key + "\": ";
    for (auto at = report.find(name); at != std::string::npos; at = report.find(name, at + 1)) {
        out.push_back(std::strtod(report.c_str() + at + name.size(), nullptr));
    }
    return out;
}

bool Near(double a, double b, double by = .5) { return a > b - by && a < b + by; }

// The processor time of this process so far, in ms.
double Worked() {
    FILETIME made{}, ended{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    return (kernel.dwLowDateTime + user.dwLowDateTime) * 1e-4;
}

// The pairs as the XR thread hands them in, on both clocks. It ends at the moment the test runs.
struct Drive {
    ds2::ProjectionCounts counts;
    ds2::PairIntervals last;
    std::uint64_t id = 0;
    double ms = 0;
    std::int64_t start;

    explicit Drive(double length) : start(ds2::QpcTicks() - Ticks(length)) {}
    std::int64_t At(double at) const { return start + Ticks(at); }
    void Show(double gap, double drawn = 0) {
        const double from = drawn ? drawn - gap : 0;  // how much later the game presented than the display's step says
        ms += gap;
        counts.Submit(last, ++id, At(ms + from), static_cast<std::int64_t>((1000 + ms) * 1e6), ds2::QpcFrequency(), true);
    }
    std::string Report() const { return counts.hitches.Report(GetTickCount64()); }
};

constexpr double kThree = 100 / 3.0, kFour = 400 / 9.0;  // display pulses of 90 Hz, in ms

}  // namespace

void* operator new(std::size_t size) {
    ++g_allocations;
    if (void* at = std::malloc(size ? size : 1)) return at;
    throw std::bad_alloc();
}
void operator delete(void* at) noexcept { std::free(at); }
void operator delete(void* at, std::size_t) noexcept { std::free(at); }

int main() {
    ds2::ResetHookTimes();
    {
        ds2::ProjectionCounts counts;
        ds2::PairIntervals last;
        const auto show = [&](std::uint64_t id, std::int64_t game, std::int64_t display) {
            return counts.Submit(last, id, game, display, 10'000'000, true);
        };
        Check(show(1, 200, 1'000'000'000) == 0, "first projection starts a timing sequence");
        Check(!show(1, 200, 1'014'000'000), "a repeat produces no interval");
        Check(show(3, 300, 1'125'000'000) == 125'000'000, "measure the display gap across a dropped publication");
        counts.Break(last);
        Check(show(4, 400, 2'000'000'000) == 0, "no interval across a flat screen");
        Check(!show(5, 500, 1'900'000'000), "a backwards display clock produces no interval");
        Check(show(6, 600, 2'100'000'000) == 0, "the next projection restarts timing after a clock error");
    }
    {
        Drive drive(500);
        for (int i = 1; i <= 3; ++i) {
            const auto present = drive.At(100 * i);
            ds2::GamePairLoad().Shown(0, nullptr, present - Ticks(20), present);
            if (i != 2) drive.Show(i == 1 ? 100 : 200);
        }
        Check(All(drive.Report(), "pair_number") == std::vector<double>{3}, "a hitch refers to the physical pair in the load ring");
    }
    {
        Drive road(40000);
        const auto now = GetTickCount64();
        for (int i = 0; i < 300; ++i) road.Show(i % 40 == 7 ? kFour : kThree);
        std::vector<double> ends;
        for (const double gap : {387., 370., 386.}) {
            const double from = road.ms;
            // Two refreshes in each: one inside, and one that began before the gap did.
            ds2::NoteCullRefresh(road.At(from + 20), road.At(from + 20 + gap / 2));
            ds2::NoteCullRefresh(road.At(from - 30), road.At(from + 10));
            road.Show(gap);
            ends.push_back(road.ms);
            for (int i = 0; i < 60; ++i) road.Show(kThree);
        }
        // The burst of 18:50:58: ten refreshes and no hitch.
        for (int i = 0; i < 10; ++i) {
            ds2::NoteCullRefresh(road.At(road.ms + 1), road.At(road.ms + 3));
            road.Show(kThree);
        }
        const auto report = road.Report();
        const auto gaps = All(report, "shown_gap_ms"), at = All(report, "tick_ms"), count = All(report, "refreshes"),
                   spent = All(report, "refresh_ms"), longest = All(report, "longest_refresh_ms"), drawn = All(report, "game_gap_ms");
        Check(gaps.size() == 3 && Near(gaps[0], 387) && Near(gaps[1], 386) && Near(gaps[2], 370),
              "only the three stalls of the road are hitches, the longest first: " + report);
        Check(Near(drawn[0], 387) && Near(drawn[2], 370), "with how long the game itself gave no picture");
        Check(Near(at[0], static_cast<double>(now) - 40000 + ends[0], 60) && Near(at[2], static_cast<double>(now) - 40000 + ends[1], 60),
              "and when, on the clock of the status and the recorder");
        Check(count[0] == 2 && count[2] == 2 && Near(spent[0], 387 / 2. + 10) && Near(spent[2], 370 / 2. + 10) && Near(longest[0], 387 / 2.),
              "each has its own refreshes, and of one that began earlier only the part inside the gap");
        const auto hooks = ds2::HookTimes();
        const auto part = hooks.substr(hooks.find("\"CullRefresh\""));
        Check(All(part, "calls")[0] == 16 && Near(All(part, "longest_us")[0], 387 / 2. * 1000, 500),
              "all sixteen refreshes are in the hook times of the status, with the longest");
    }
    {
        Drive menu(60000);
        for (int i = 0; i < 5; ++i) menu.Show(kThree);
        menu.counts.Break(menu.last);
        menu.Show(9000);
        for (int i = 0; i < 5; ++i) menu.Show(kThree);
        Check(menu.Report() == "[]", "a menu, a fade or a loading screen is no hitch");
        menu.Show(kThree, 95);
        Check(menu.Report() == "[]", "nor is a late picture that the headset did not wait for");
    }
    {
        Drive long_play(80000);
        for (int i = 0; i < 40; ++i) long_play.Show(60 + (i * 7) % 40), long_play.Show(kThree);
        const auto gaps = All(long_play.Report(), "shown_gap_ms");
        bool worst = gaps.size() == ds2::HitchLog::kKept;
        for (std::size_t i = 0; worst && i < gaps.size(); ++i) worst = Near(gaps[i], 99. - static_cast<double>(i), .01);
        Check(worst, "a long session keeps its sixteen worst, whatever their order");
        long_play.counts.Reset();
        long_play.last = {};
        Check(long_play.Report() == "[]", "and a new session starts without them");
        long_play.Show(kThree), long_play.Show(120);
        Check(All(long_play.Report(), "shown_gap_ms").size() == 1, "but notes its own");
    }
    {
        // What the game loads and computes in the gap. This process stands in for it.
        wchar_t folder[MAX_PATH]{}, name[MAX_PATH]{};
        GetTempPathW(MAX_PATH, folder);
        GetTempFileNameW(folder, L"hit", 0, name);
        const HANDLE file = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        std::vector<char> block(8 << 20, 'x');
        DWORD moved = 0;
        const bool wrote = file != INVALID_HANDLE_VALUE && WriteFile(file, block.data(), static_cast<DWORD>(block.size()), &moved, nullptr);
        const auto load_all = [&] {
            SetFilePointer(file, 0, nullptr, FILE_BEGIN);
            return wrote && ReadFile(file, block.data(), static_cast<DWORD>(block.size()), &moved, nullptr);
        };
        Drive load(10000);
        const bool earlier = load_all();  // in the usual course of the game
        load.Show(kThree), load.Show(300);
        const bool read = earlier && load_all();
        // On a busy machine 100 ms of work can take much longer than that on the clock.
        for (const auto until = Worked() + 100; Worked() < until;) {
        }
        load.Show(200);
        CloseHandle(file);
        const auto report = load.Report();
        const auto mb = All(report, "read_mb"), reads = All(report, "reads"), cpu = All(report, "cpu_ms");
        Check(read && mb.size() == 2 && mb[0] < 1 && mb[1] >= 8 && mb[1] < 9 && reads[1] >= 1,
              "what was read from the disk belongs to its own gap: " + report);
        Check(cpu[1] >= 100 && cpu[0] < 100, "and so does the time the processor worked");
    }
    {
        // Where the headset's loop stood, from any frame since the last new pair, and in its own gap only.
        Drive held(2000);
        held.Show(kThree);
        held.counts.hitches.Step({core::FrameStep::WaitFrame, Ticks(8)});
        held.counts.hitches.Step({core::FrameStep::EndFrame, Ticks(600)});
        held.counts.hitches.Step({core::FrameStep::WaitFrame, Ticks(9)});
        held.Show(700);
        held.counts.hitches.Step({core::FrameStep::Draw, Ticks(70)});
        held.Show(100);
        const auto report = held.Report();
        const auto took = All(report, "step_ms");
        const auto end = report.find("\"step\": \"end the frame\""), draw = report.find("\"step\": \"draw\"");
        Check(took.size() == 2 && Near(took[0], 600) && Near(took[1], 70) && end != std::string::npos && draw != std::string::npos && end < draw,
              "a gap names the longest step of its own frames: " + report);
        held.counts.hitches.Step({core::FrameStep::Draw, Ticks(900)});
        held.counts.Reset();
        held.Show(150);
        const auto anew = All(held.Report(), "step_ms");
        Check(anew.size() == 1 && anew[0] == 0, "a new session knows nothing of the last one's steps: " + held.Report());
    }
    {
        // His runtime moves the display time on only one frame after the one it held. In the five seconds after 23:21:52 of 23 December the
        // pair in between was at times shown on time, and five of the fourteen hitches named an ordinary wait of 10 ms.
        Drive late(2000);
        late.Show(kThree);
        late.counts.hitches.Step({core::FrameStep::EndFrame, Ticks(66)});
        late.Show(kFour);
        late.counts.hitches.Step({core::FrameStep::WaitFrame, Ticks(10)});
        late.Show(90);
        late.counts.hitches.Step({core::FrameStep::WaitFrame, Ticks(9)});
        late.Show(80);
        const auto report = late.Report();
        const auto took = All(report, "step_ms");
        Check(took.size() == 2 && Near(took[0], 66) && report.find("end the frame") < report.find("wait for the frame"),
              "the step that held the pair before, which was not late itself, is told with the gap that it made: " + report);
        Check(Near(took[1], 9), "and with that gap only");
        late.Show(kThree);
        late.counts.hitches.Step({core::FrameStep::Draw, Ticks(66)});
        late.Show(kThree);
        for (int i = 0; i < 3; ++i) late.counts.hitches.Step({core::FrameStep::WaitFrame, Ticks(8)}), late.Show(kThree);
        late.Show(70);
        const auto after = All(late.Report(), "step_ms");
        Check(after.size() == 3 && Near(after[2], 8), "a step from longer ago is not: " + late.Report());
    }
    {
        // The status reads while the XR thread writes: a hitch is never half of one and half of another.
        ds2::HitchLog log;
        std::atomic<bool> stop{false};
        std::thread writer([&] {
            for (std::int64_t i = 0; !stop; ++i) {
                const auto gap = 50 + i % 1000;  // each longer than the last, so each is written
                if (gap == 50) log.Reset();
                log.Pair(true, gap * 1'000'000, 0, Ticks(static_cast<double>(gap)));
            }
        });
        unsigned seen = 0, torn = 0;
        for (const auto until = GetTickCount64() + 20000; seen < 50000 && GetTickCount64() < until;) {
            const auto report = log.Report(0);
            const auto shown = All(report, "shown_gap_ms"), drawn = All(report, "game_gap_ms");
            for (std::size_t k = 0; k < shown.size() && k < drawn.size(); ++k) ++seen, torn += !Near(shown[k], drawn[k], .01);
        }
        stop = true;
        writer.join();
        Check(seen >= 50000 && !torn, "a status in the middle of a hitch reads whole entries (" + std::to_string(torn) + " of " + std::to_string(seen) + " torn)");
    }
    {
        Drive cost(1);
        constexpr int kPairs = 200000;
        const auto before = g_allocations.load();
        auto from = ds2::QpcTicks();
        for (int i = 0; i < kPairs; ++i) cost.Show(kThree);
        const double pair = static_cast<double>(ds2::QpcTicks() - from) * 1e6 / static_cast<double>(ds2::QpcFrequency()) / kPairs;
        from = ds2::QpcTicks();
        for (int i = 0; i < kPairs; ++i) ds2::NoteCullRefresh(from, from + 1);
        const double refresh = static_cast<double>(ds2::QpcTicks() - from) * 1e6 / static_cast<double>(ds2::QpcFrequency()) / kPairs;
        for (int i = 0; i < 100; ++i) cost.Show(100 + i);
        const auto allocated = g_allocations.load() - before;
        std::printf("a pair costs %.2f us and a refresh %.3f us\n", pair, refresh);
        Check(!allocated, "neither a pair, a refresh nor a hitch allocates");
        Check(pair < 50 && refresh < 5, "and their cost cannot be noticed in a frame of 24 ms");
    }
    std::puts("hitch log: all passed");
}
