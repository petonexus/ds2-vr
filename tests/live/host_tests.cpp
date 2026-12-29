// The host and real DLLs, in this process: "the game" is one function and the threads that call it without a pause.
//   host_tests <folder with the small mods> <case>
#include <windows.h>

#include <psapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <latch>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "loader/live/command.h"

namespace {

using namespace ds2vr;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

[[noreturn]] void Fail(const std::string& what) {
    std::printf("FAIL: %s\n", what.c_str());
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    std::abort();
}
void Check(bool ok, const std::string& what) {
    if (!ok) Fail(what);
    std::printf("ok: %s\n", what.c_str());
}

// The game's function. The loop keeps it long enough to be hooked and slow enough to be caught inside.
std::atomic<int> g_asked_13 = 0;
__declspec(noinline) float Number(float number) {
    if (number == 13) ++g_asked_13;
    volatile float answer = number;
    for (int i = 0; i < 20; ++i) answer = answer + 1;
    return answer - 20;
}
float (*volatile g_number)(float) = &Number;  // so the compiler never answers for it

// Threads of the game that call Number until told to stop.
class Busy {
public:
    explicit Busy(int count) {
        for (int i = 0; i < count; ++i) {
            threads_.emplace_back([this] {
                // Six callers on a two-core runner must share the CPU with the threads draining the previous version.
                unsigned batch = 0;
                while (!stop_) {
                    const float answer = g_number(100);
                    if (answer != 100 && answer != 101 && answer != 102) wrong_ = true;
                    ++calls_;
                    if (++batch % 1024 == 0) SwitchToThread();
                }
            });
        }
    }
    void Stop() {
        stop_ = true;
        for (std::thread& thread : threads_) thread.join();
        threads_.clear();
    }
    bool wrong() const { return wrong_; }
    std::uint64_t calls() const { return calls_; }

private:
    std::atomic<bool> stop_ = false, wrong_ = false;
    std::atomic<std::uint64_t> calls_ = 0;
    std::vector<std::thread> threads_;
};

struct Used {
    std::size_t memory, handles, threads, modules;
};
Used Count() {
    PROCESS_MEMORY_COUNTERS_EX memory{sizeof memory};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
    DWORD handles = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    HMODULE modules[1024];
    DWORD bytes = 0;
    EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes);
    for (DWORD i = 0; i < bytes / sizeof(HMODULE); ++i) {
        char file[MAX_PATH]{};
        GetModuleBaseNameA(GetCurrentProcess(), modules[i], file, MAX_PATH);
        std::printf(" %s", file);
    }
    std::puts("");
    std::size_t threads = 0;
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{sizeof entry};
    for (BOOL more = Thread32First(list, &entry); more; more = Thread32Next(list, &entry)) {
        threads += entry.th32OwnerProcessID == GetCurrentProcessId();
    }
    CloseHandle(list);
    return {memory.PrivateUsage, handles, threads, bytes / sizeof(HMODULE)};
}

class Bench {
public:
    Bench(fs::path mods, const std::string& name)
        : mods_(std::move(mods)), work_(mods_ / ("case-" + name)), log_(Open(work_)),
          host_(*new Host(log_, work_.wstring(), {{"number", reinterpret_cast<void*>(&Number)}},
                          name == "edge" ? Host::Limits{300ms, 1000ms, 5000ms} : Host::Limits{})),
          reloader_(*new Reloader(host_, work_ / "mod.dll")) {}

    // What a finished build does: the file the host watches is written over.
    void Build(const std::string& mod) {
        std::error_code error;
        fs::copy_file(mods_ / (mod + ".dll"), work_ / "mod.dll", fs::copy_options::overwrite_existing, error);
        Check(!error, "the build can write " + mod + " over the DLL in use " + error.message());
        fs::last_write_time(work_ / "mod.dll", fs::file_time_type::clock::now() + std::chrono::seconds(++builds_));
    }
    bool Load(const std::string& mod, std::string& why, bool job = false) {
        return reloader_.Load(mods_ / (mod + ".dll"), why, job);
    }
    void Use(const std::string& mod) {
        std::string why;
        if (!Load(mod, why)) Fail(mod + " does not run: " + why);
    }
    std::string Log() const {
        std::ifstream file(work_ / "ds2vr.log");
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }
    std::string Ask(const std::string& request) {
        Live live{host_, reloader_};
        return Respond(live, request);
    }
    Host& host() { return host_; }
    Reloader& reloader() { return reloader_; }

private:
    static ds2vr::Log& Open(const fs::path& folder) {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
        auto* log = new ds2vr::Log;
        Check(log->Open(folder.wstring()), "the log opens");
        return *log;
    }
    fs::path mods_, work_;
    ds2vr::Log& log_;
    Host& host_;
    Reloader& reloader_;
    int builds_ = 0;
};

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void Swap(Bench& bench) {
    Check(g_number(1) == 1, "the game's own answer");
    bench.Build("adds_one");
    bench.reloader().Poll();
    Check(g_number(1) == 2, "the first version answers");
    bench.Build("adds_two");
    bench.reloader().Poll();
    Check(g_number(1) == 3, "a new build takes its place");
    Check(Has(bench.Log(), "kept \"from adds_one\""), "the first version left a note to the second");
    Check(Has(bench.Ask("name"), "adds_two"), "the running mod answers its own commands");
    Check(Has(bench.Ask("status"), "\"version\": 2"), "the status names the version");
    Check(Has(bench.Ask("nothing like this"), "\"ok\": false"), "an unknown command is refused");
    const std::string before = bench.Log();
    bench.reloader().Poll();
    Check(bench.Log() == before, "a build that did not change is left alone");
    std::string why;
    Check(bench.host().TurnOff(why) && g_number(1) == 1, "turned off, the game answers for itself");
}

// A version brings a row of the hook map that the host was not built with.
void Finds(Bench& bench) {
    const auto bytes = [](std::size_t count) {
        std::string pattern;
        for (std::size_t i = 0; i < count; ++i) {
            char byte[4];
            std::snprintf(byte, sizeof byte, "%02X ", reinterpret_cast<const unsigned char*>(&Number)[i]);
            pattern += byte;
        }
        pattern.pop_back();
        return pattern;
    };
    const std::string whole = bytes(48), shorter = bytes(40);  // before the hook changes them
    std::string why;
    SetEnvironmentVariableA("DS2VR_TEST_PATTERN", (bytes(12) + " " + bytes(12)).c_str());
    Check(!bench.Load("finds", why) && Has(why, "not found") && Has(bench.Log(), "a number of this version is not there"),
          "bytes that the game does not have: " + why);
    auto* code = reinterpret_cast<unsigned char*>(&Number);
    DWORD before = 0;
    Check(VirtualProtect(code, 48, PAGE_EXECUTE_READWRITE, &before), "somebody else may write to the function");
    SetEnvironmentVariableA("DS2VR_TEST_PATTERN", bytes(44).c_str());
    ++code[40];
    Check(!bench.Load("finds", why) && Has(bench.Log(), "has other bytes in the running game"),
          "a function that somebody else has changed is left alone");
    --code[40];
    Check(VirtualProtect(code, 48, before, &before), "and it is as before");
    SetEnvironmentVariableA("DS2VR_TEST_PATTERN", whole.c_str());
    bench.Use("finds");
    Check(g_number(1) == 2, "a version with the right bytes finds the function and answers for it");
    Check(bytes(48) != whole, "the hook changed the first bytes of the function");
    SetEnvironmentVariableA("DS2VR_TEST_PATTERN", shorter.c_str());
    bench.Use("finds");
    Check(g_number(1) == 2 && bench.host().Now().hooks == 1, "and the next one finds the same function by other bytes");
    Check(bench.host().Hooked("a number of this version") && !bench.host().Hooked("another"), "the host knows its own hook");
}

void QueueDuringPoll(Bench& bench) {
    const auto name = L"Local\\ds2vr-test-let-go-" + std::to_wstring(GetCurrentProcessId());
    const HANDLE release = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    Check(release != nullptr, "create a release event");
    bench.Build("loops");
    bench.reloader().Poll();
    std::thread player([] { g_number(13); });
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!g_asked_13 && std::chrono::steady_clock::now() < deadline) Sleep(1);
    Check(g_asked_13 != 0, "the original call entered the first version");
    bench.Build("adds_one");
    std::thread poll([&] { bench.reloader().Poll(); });
    while (g_number(1) != 1 && std::chrono::steady_clock::now() < deadline) Sleep(1);
    Check(g_number(1) == 1, "poll is draining a call in the old version");
    std::thread resume([&] {
        Sleep(100);
        SetEvent(release);
    });
    std::string why;
    const bool ok = bench.Load("adds_two", why, true);
    resume.join();
    player.join();
    poll.join();
    CloseHandle(release);
    Check(ok, "a queued build waits for the in-flight poll: " + why);
    Check(g_number(1) == 3 && bench.host().Now().version == 3, "the queued build is active exactly once");
}

void Broken(Bench& bench) {
    bench.Use("adds_one");
    std::string why;
    Check(!bench.Load("refuses", why) && Has(why, "it does not want to") && Has(why, "version 1 is back"), why);
    Check(g_number(1) == 2, "the version before it answers again");
    Check(!bench.Load("stranger", why) && Has(why, "another host"), why);
    Check(g_number(1) == 2, "a mod of another contract changes nothing");
    std::ofstream(bench.reloader().dll().parent_path() / "half.dll", std::ios::binary) << "MZ and then the linker stopped";
    Check(!bench.Load("half", why) && Has(why, "does not load"), why);
    Check(!bench.Load("missing", why) && Has(why, "not there"), why);
    Check(g_number(1) == 2, "half a DLL and no DLL change nothing");
}

void CloseDuringPublication() {
    int original = 0, detour = 0;
    detail::GatePublication publication;
    const std::atomic<std::size_t> count = 2;
    const struct { void* original; void* detour; } places[2]{{&original, &detour}, {&original, &detour}};
    std::latch publishing{1}, closed{1};

    struct Way {
        std::atomic<void*> target;
        void* first_detour = nullptr;
        std::latch* publishing = nullptr;
        std::latch* closed = nullptr;

        void operator=(void* next) {
            target = next;
            if (next == first_detour) {
                publishing->count_down();
                closed->wait();
            }
        }
    };
    Way ways[2]{{&original, &detour, &publishing, &closed}, {&original}};
    std::thread fault([&] {
        publishing.wait();
        publication.Close(places, ways, count);
        closed.count_down();
    });
    publication.Open(places, ways, count);
    fault.join();
    Check(!publication.open() && ways[0].target == &original && ways[1].target == &original,
          "closing during publication leaves every route on the original");

    // Stop may have already decided to reopen a busy version when its detour faults.
    // That stale decision must not reopen the version, even before Host reports the fault.
    ways[0].first_detour = nullptr;
    publication.Fault(places, ways, count);
    publication.Open(places, ways, count);
    Check(!publication.open() && ways[0].target == &original && ways[1].target == &original,
          "reopening a busy version cannot override a fault");
    publication.ResetFault();
    publication.Open(places, ways, count);
    Check(publication.open() && ways[0].target == &detour && ways[1].target == &detour,
          "a replacement version can publish after the fault is cleared");
}

void Faults(Bench& bench) {
    CloseDuringPublication();
    bench.Use("faults");
    Check(g_number(1) == 2, "it runs until it faults");
    Check(g_number(13) == 13, "the call that faulted gives the game's own answer");
    Check(g_asked_13 == 1, "and the game did it once, not again after the fault");
    Check(g_number(1) == 1, "after the fault the game answers for itself");
    Check(bench.host().Now().faults == 1 && Has(bench.host().Now().last_fault, "0xC0000005 at mod+0x"),
          "the fault is told: " + bench.host().Now().last_fault);
    const auto reports = fs::path(bench.host().folder()) / "faults";
    const std::string answer = bench.Ask("faults");
    Check(Has(answer, "small_mod.cpp:") && Has(answer, "Number") && Has(answer, ".dmp"), "stack, symbols and dump");
    for (int i = 0; i < 5; ++i) {
        // The polling thread can start cleanup while a reload is replacing the failed version.
        // Once the replacement is live, that cleanup must not stop it.
        std::jthread cleanup([&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                bench.host().Tend();
                SwitchToThread();
            }
        });
        bench.Use("faults");
        cleanup.request_stop();
        cleanup.join();
        Check(g_number(1) == 2, "a concurrent cleanup leaves the replacement running");
        g_number(13);
    }
    int dumps = 0, stacks = 0;
    for (const auto& file : fs::directory_iterator(reports)) {
        if (file.path().extension() == ".dmp") {
            char signature[4]{};
            std::ifstream(file.path(), std::ios::binary).read(signature, 4);
            Check(std::string(signature, 4) == "MDMP", "a minidump");
            ++dumps;
        }
        stacks += file.path().extension() == ".txt";
    }
    Check(dumps == 5 && stacks == 5, "the last five pairs");
    bench.host().Tend();
    bench.Use("adds_two");
    Check(g_number(1) == 3, "the next version comes in");
}

void Stuck(Bench& bench) {
    const HANDLE let_go = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\ds2vr-test-let-go-" + std::to_wstring(GetCurrentProcessId())).c_str());
    bench.Use("loops");
    std::atomic<float> answer = 0;
    std::thread game([&] { answer = g_number(13); });
    while (bench.host().Now().running && answer == 0) {
        std::string why;
        const auto start = std::chrono::steady_clock::now();
        if (bench.Load("adds_two", why)) {  // the other thread had not reached the mod yet
            bench.Use("loops");
            game.join();
            answer = 0;
            game = std::thread([&] { answer = g_number(13); });
            Sleep(50);
            continue;
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        Check(Has(why, "still busy: 1 calls"), why);
        Check(seconds >= 2 && seconds < 4, "it gives up in " + std::to_string(seconds) + " s");
        break;
    }
    Check(g_number(1) == 2, "the version that is stuck goes on answering the others");
    SetEvent(let_go);
    game.join();
    Check(answer == 14, "the stuck call ends in the version it began in");
    bench.Use("adds_two");
    Check(g_number(1) == 3, "then the next version comes in");
}

// A thread that no hook counted is still at an instruction of the mod, so the mod's memory cannot go.
void Edge(Bench& bench) {
    bench.Use("adds_one");
    HMODULE module = nullptr;
    HMODULE modules[256];
    DWORD bytes = 0;
    EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes);
    for (DWORD i = 0; i < bytes / sizeof(HMODULE); ++i) {
        if (GetProcAddress(modules[i], "Linger")) module = modules[i];
    }
    Check(module != nullptr, "the running mod is found");
    const auto linger = reinterpret_cast<void (*)(std::atomic<int>*)>(GetProcAddress(module, "Linger"));
    std::atomic<int> stage = 0;
    std::thread thread([&] { linger(&stage); });
    while (stage == 0) Sleep(1);
    std::string why;
    Check(!bench.Load("adds_two", why) && Has(why, "still busy"), why);
    Check(g_number(1) == 2, "the version goes on");
    stage = 2;
    thread.join();
    bench.Use("adds_two");
    Check(g_number(1) == 3, "once the thread is out, the next version comes in");
}

// Versions change under threads that never stop calling, and nothing is left behind.
void Hundred(Bench& bench) {
    // Windows sometimes loads this lazily between counts. Include it in both measurements.
    const HMODULE appcore = LoadLibraryExW(L"kernel.appcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    for (int i = 0; i < 10; ++i) bench.Use(i % 2 ? "adds_one" : "adds_two");
    Busy game(6);
    const Used before = Count();
    for (int i = 0; i < 100; ++i) bench.Use(i % 2 ? "adds_one" : "adds_two");
    const Used after = Count();
    const std::uint64_t calls = game.calls();
    game.Stop();
    if (appcore) FreeLibrary(appcore);
    Check(!game.wrong() && calls > 10000, "every one of " + std::to_string(calls) + " calls got an answer of some version");
    std::printf("memory %zu -> %zu KB, handles %zu -> %zu, threads %zu -> %zu, modules %zu -> %zu\n", before.memory / 1024,
                after.memory / 1024, before.handles, after.handles, before.threads, after.threads, before.modules,
                after.modules);
    Check(!Has(bench.Log(), "did not stop well"), "all versions stopped");
    Check(after.threads <= before.threads && after.modules <= before.modules, "no thread and no DLL is left");
    Check(after.handles <= before.handles + 5, "no handle is left");
#ifndef __SANITIZE_ADDRESS__  // it keeps freed memory on purpose
    Check(after.memory < before.memory + 2 * 1024 * 1024, "no memory is left");
#endif
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) Fail("give the folder of the mods and a case");
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const std::string name = argv[2];
    Bench bench(argv[1], name);
    name == "swap"      ? Swap(bench)
    : name == "queue_poll" ? QueueDuringPoll(bench)
    : name == "finds"   ? Finds(bench)
    : name == "broken"  ? Broken(bench)
    : name == "faults"  ? Faults(bench)
    : name == "stuck"   ? Stuck(bench)
    : name == "edge"    ? Edge(bench)
    : name == "hundred" ? Hundred(bench)
                        : Fail("no case " + name);
    std::fflush(stdout);
    return 0;
}
