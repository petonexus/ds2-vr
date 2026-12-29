// The whole chain in the stand-in game: version.dll brings the host in, the host brings the mod, the mod shows the room
// in VR, and the mod changes while the game goes on.
//   game_test <fake_game.exe> <folder of the lab mods> <the real mod's DLL>
#include "running_game.h"

#include <dbghelp.h>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace livetest;

namespace {

bool SavedContext(const std::string& bytes, const MINIDUMP_EXCEPTION_STREAM& exception) {
    const auto& record = exception.ThreadContext;
    if (record.DataSize < sizeof(CONTEXT) || record.Rva > bytes.size() ||
        record.DataSize > bytes.size() - record.Rva) return false;
    CONTEXT context{};
    std::memcpy(&context, bytes.data() + record.Rva, sizeof context);
    return (context.ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL &&
           context.Rip == exception.ExceptionRecord.ExceptionAddress;
}

// The in-process dump must retain the original exception without suspending unrelated
// threads, including a new status worker that may be entering a DLL.
void CheckDump(const fs::path& folder) {
    fs::path path;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (entry.path().extension() == ".dmp") path = entry.path();
    }
    std::ifstream input(path, std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>{input}, {});
    void* threads = nullptr;
    void* fault = nullptr;
    ULONG thread_size = 0, fault_size = 0;
    Check(!bytes.empty() && MiniDumpReadDumpStream(bytes.data(), ThreadListStream, nullptr, &threads, &thread_size) &&
              thread_size >= sizeof(MINIDUMP_THREAD_LIST) &&
              MiniDumpReadDumpStream(bytes.data(), ExceptionStream, nullptr, &fault, &fault_size) &&
              fault_size >= sizeof(MINIDUMP_EXCEPTION_STREAM),
          "the dump contains threads and the exception");
    const auto& list = *static_cast<const MINIDUMP_THREAD_LIST*>(threads);
    const auto& exception = *static_cast<const MINIDUMP_EXCEPTION_STREAM*>(fault);
    Check(list.NumberOfThreads == 1 && list.Threads[0].ThreadId == exception.ThreadId &&
              exception.ExceptionRecord.ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
              SavedContext(bytes, exception),
          "the dump keeps only the faulting thread and its exception context");
    auto broken = exception;
    broken.ThreadContext.Rva = static_cast<RVA>(bytes.size() - 1);
    Check(!SavedContext(bytes, broken), "a context beyond the end of the dump is rejected");
    broken = exception;
    broken.ThreadContext.DataSize = 1;
    Check(!SavedContext(bytes, broken), "a truncated context is rejected");
    broken = exception;
    ++broken.ExceptionRecord.ExceptionAddress;
    Check(!SavedContext(bytes, broken), "the saved instruction pointer must match the original fault");
}

struct Seen {
    int magenta = 0, cyan = 0;
    double middle = 0;  // of the column, across the picture
};

Seen Look(const fs::path& file) {
    const sim::Picture picture(file);
    Seen seen;
    double sum = 0;
    for (UINT y = 0; y < picture.height(); y += 4) {
        for (UINT x = 0; x < picture.width(); x += 4) {
            const sim::Pixel p = picture.at(x, y);
            const bool magenta = p.red > 100 && p.blue > 100 && p.green * 2 < p.red;
            const bool cyan = p.green > 100 && p.blue > 100 && p.red * 2 < p.green;
            seen.magenta += magenta;
            seen.cyan += cyan;
            if (magenta || cyan) sum += x;
        }
    }
    const int count = seen.magenta + seen.cyan;
    seen.middle = count ? sum / count : 0;
    return seen;
}

// What a finished build does. The write time moves even when two builds come in the same tick.
void Build(const fs::path& from, const fs::path& to) {
    static int builds = 0;
    std::error_code error;
    fs::copy_file(fs::path(from).replace_extension(".pdb"), fs::path(to).replace_extension(".pdb"),
                  fs::copy_options::overwrite_existing);
    // Publish bytes and timestamp together. Otherwise a poll between copy_file and last_write_time sees two builds.
    auto ready = fs::path(to).replace_extension(".ready");
    fs::copy_file(from, ready, fs::copy_options::overwrite_existing, error);
    if (error) Fail("the build cannot write " + ready.string() + ": " + error.message());
    fs::last_write_time(ready, fs::file_time_type::clock::now() + std::chrono::seconds(++builds));
    fs::rename(ready, to);
}

void CheckPadAxes(RunningGame& game, bool disconnected) {
    using fakegame::PadAxes;
    auto& state = game.state();
    auto pause = [&] {
        state.pause_pad = true;
        game.Until("a gap in stick polling", [&] { return state.paused.load(); });
    };
    auto expect_release = [&](DWORD last, std::uint64_t held_axes) {
        if (disconnected) {
            game.Until("a successful neutral poll with a new packet", [&] { return state.pad_neutral_packet > last; }, 2);
            game.Until("XInput to report disconnection again",
                       [&] { return state.pad_result == ERROR_DEVICE_NOT_CONNECTED; }, 2);
        } else {
            game.Until("the physical controller to take over",
                       [&] { return state.pad_packet != last && state.pad_axes != held_axes; }, 2);
        }
    };
    constexpr auto ok = "\"ok\": true";
    constexpr auto refused = "\"ok\": false";
    pause();
    const DWORD before_first = state.pad_packet;
    Check(Has(game.Ask("pad a+lt+lx=-32768+ly=18000+rx=32767+ry=-20000 250"), ok), "press both sticks and the chord");
    Sleep(400);  // The duration begins when XInput first reads the command.
    state.pause_pad = false;
    game.Until("the exact two sticks and chord", [&] {
        return state.pad_axes == PadAxes(-32768, 18000, 32767, -20000) && state.chord;
    }, 1);
    expect_release(before_first, PadAxes(-32768, 18000, 32767, -20000));

    Check(Has(game.Ask("pad lx=22000+ly=0+rx=-16000+ry=0 5000"), ok), "set explicit zero axes for a long press");
    game.Until("the second stick pattern", [&] { return state.pad_axes == PadAxes(22000, 0, -16000, 0); }, 1);
    for (const auto* invalid : {"lx=32768", "lx=-32769", "rx=2.5", "ly=", "ry=1+ry=2", "lx=2+", "axis=2000"}) {
        Check(Has(game.Ask(std::string("pad ") + invalid + " 100"), refused), "refuse malformed axis command");
    }
    Check(Has(game.Ask("pad cancel 1"), refused), "cancel takes no duration");
    Check(state.pad_axes == PadAxes(22000, 0, -16000, 0), "invalid commands leave the active sticks alone");
    const DWORD active_packet = state.pad_packet;
    Check(Has(game.Ask("pad cancel"), ok), "cancel a held stick");
    expect_release(active_packet, PadAxes(22000, 0, -16000, 0));

    for (const bool cancel : {false, true}) {
        pause();
        const DWORD previous = state.pad_packet;
        Check(Has(game.Ask("pad lx=21345+ly=22345+rx=23345+ry=24345 1000"), ok), "queue a press before a poll");
        if (cancel) Check(Has(game.Ask("pad cancel"), ok), "cancel the pending press");
        else Sleep(1100);  // The one-second admission window has elapsed.
        const auto turns = state.turns.load();
        state.pause_pad = false;
        game.Until("polling after the pending press", [&] { return state.turns > turns + 8; });
        Check(state.pad_axes != PadAxes(21345, 22345, 23345, 24345) && (!disconnected || state.pad_packet == previous),
              "an expired or cancelled pending press never connects a controller");
    }
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (count == 2) {
        auto local = sim::RunFolder() / "local";
        fs::create_directories(local);
        RunningGame player(arguments[1], local, L"");
        player.Until("the player to draw", [&] { return player.state().turns > 50; });
        const auto log = sim::ReadShared(local / "ds2vr" / "ds2vr.log");
        Check(Has(log, "version 1 is running") && !Has(log, "commands at"), "a player session without commands: " + log);
        Check(player.Close() == 0, "the player closes normally");
        return 0;
    }
    if (count != 4) Fail("give the game, the folder of the lab mods and the real mod");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const fs::path mods = arguments[2], work = sim::RunFolder() / "local", mod = sim::RunFolder() / "build" / "mod.dll";
    fs::create_directories(mod.parent_path());
    fs::create_directories(work);
    Build(mods / "lab_mod_magenta.dll", mod);
    const fs::path pictures = work / "ds2vr";

    RunningGame game(arguments[1], work, mod);
    game.Until("the first version", [&] { return Has(game.Ask("status"), "\"version\": 1,"); });
    Check(Has(game.Ask("shot first"), "\"ok\": true"), "both eyes and the screen are saved");
    const Seen left = Look(pictures / "first_left.png"), right = Look(pictures / "first_right.png"),
               screen = Look(pictures / "first_screen.png");
    Check(left.magenta > 200 && left.cyan == 0 && right.magenta > 200, "the first version shows its column to both eyes");
    Check(left.middle > right.middle + 1, "the left eye sees it further to the right: " + std::to_string(left.middle) +
                                              " and " + std::to_string(right.middle));
    Check(screen.magenta == 0, "the game's own picture has no column");

    Check(game.state().offline, "development refuses network sockets");
    const bool pad_disconnected = game.state().pad_result == ERROR_DEVICE_NOT_CONNECTED;
    game.state().pause_pad = true;
    game.Until("a gap in controller polling", [&] { return game.state().paused.load(); });
    Check(Has(game.Ask("pad nowhere 200"), "\"ok\": false"), "unknown buttons refused");
    Check(Has(game.Ask("pad a+lt 200"), "\"ok\": true"), "press buttons");
    Sleep(300);  // the first poll comes later than the intended duration
    game.state().pause_pad = false;
    game.Until("both buttons", [&] { return game.state().chord.load(); }, 1);
    game.Until("release", [&] { return !game.state().chord; }, 1);
    CheckPadAxes(game, pad_disconnected);
    game.state().longest_ms = 0;
    const std::uint64_t turns = game.state().turns;
    const auto built = std::chrono::steady_clock::now();
    Build(mods / "lab_mod_cyan.dll", mod);
    game.Until("the second version", [&] { return Has(game.Ask("status"), "\"version\": 2,"); });
    Check(Has(game.Ask("shot second"), "\"ok\": true"), "the second version shows frames");
    const double seconds = RunningGame::Since(built);
    Check(Has(game.Ask("pad a+lt 200"), "\"ok\": true"), "press after swapping");
    game.Until("buttons after swapping", [&] { return game.state().chord.load(); }, 1);
    const Seen after = Look(pictures / "second_left.png");
    Check(after.cyan > 200 && after.magenta == 0, "what the eyes see is the new version's");
    Check(seconds < 3, "from the built DLL to its picture: " + std::to_string(seconds) + " s");
    std::printf("the game's longest frame meanwhile: %.0f ms, %llu frames\n", game.state().longest_ms.load(),
                static_cast<unsigned long long>(game.state().turns - turns));
    Check(game.state().longest_ms < 1000, "the game never stood still for a second");

    Check(Has(game.Ask("set column.width 1.2"), "\"ok\": true") && Has(game.Ask("shot wide"), "\"ok\": true"), "a value changes");
    const Seen wide = Look(pictures / "wide_left.png");
    Check(wide.cyan > after.cyan * 3 / 2, "and is seen at once, with no new build");
    Check(Has(game.Ask("set head.raise 0.5"), "\"ok\": true"), "the game's camera is raised");
    game.Until("the game to use it", [&] { return sim::Near(game.state().head_height, 2.1f); });
    Check(Has(game.Ask("set nothing 1"), "\"ok\": false"), "a value that does not exist is refused");

    const auto type = game.Ask("type LabCounter");
    Check(Has(type, "\"size\": 16") && Has(type, "ticks"), "record and field: " + type);
    Check(Has(game.Ask("type Missing"), "\"ok\": false"), "missing record");
    auto found = game.Ask("find LabCounter");
    const std::string address = std::to_string(game.state().counter.load());
    Check(Has(found, address), "object by its vtable: " + found);
    const auto field = std::to_string(game.state().counter + 12);
    Check(Has(game.Ask("write " + field + " 42"), "\"ok\": true"), "write a field");
    game.Until("the game to see the write", [&] { return game.state().setting == 42; });
    Check(Has(game.Ask("read " + field), "\"value\": 42"), "read a field");
    Check(Has(game.Ask("write 1 1"), "\"ok\": false"), "invalid address refused");
    Check(Has(game.Ask("call GameAdd 7"), "\"value\": 49"), "call on the frame thread");
    const auto stereo = game.Ask("stereo");
    Check(Has(stereo, "\"ok\": false") && Has(stereo, "SourceSetConsumer") && Has(stereo, "SecondarySun"),
          "the development host rejects missing stereo sites together");
    for (int i = 0; i < 8; ++i) {
        const auto hit = game.Ask("watch " + std::to_string(game.state().counter + 8));
        Check(Has(hit, "\"ok\": true") && Has(hit, "fake_game.exe"), "frame thread writer: " + hit);
    }
    Check(Has(game.Ask("watch " + field + " 4 100"), "no access seen"), "no writer times out");
    Check(Has(game.Ask("fault"), "\"ok\": true"), "the mod is told to fault");
    game.Until("the fault", [&] { return Has(game.Ask("status"), "\"faults\": 1,"); });
    Check(Has(game.Ask("faults"), "mod.cpp:"), "the swapped build still has its own symbols");
    CheckDump(pictures / "faults");
    const std::uint64_t fault = game.state().turns;
    game.Until("the game to go on", [&] { return game.state().turns > fault + 60; });
    Check(Has(game.Ask("status"), "\"running\": false"), "the mod is off and the game plays on");
    game.Until("the game's own camera", [&] { return sim::Near(game.state().head_height, 1.6f); });
    Build(mods / "lab_mod_magenta.dll", mod);
    game.Until("the next version", [&] { return Has(game.Ask("status"), "\"version\": 3,"); });
    Check(Has(game.Ask("shot third"), "\"ok\": true") && Look(pictures / "third_left.png").magenta > 200,
          "after the fault the next version shows its picture");

    const std::string answer = game.Ask("reload \"" + fs::path(arguments[3]).string() + "\"");
    Check(Has(answer, "\"ok\": true"), "the real mod takes over: " + answer);
    game.Until("its frames", [&] { return !Has(game.Ask("status"), "\"fps\": 0,"); });

    const std::uint64_t own = game.state().frames, all = game.state().turns;
    Check(own >= all && own <= all + 2, "through all of it the game did each of its frames once");
    Check(game.Close() == 0, "the game closes as usual");
    std::printf("%s", sim::ReadShared(work / "ds2vr" / "ds2vr.log").c_str());
    return 0;
}
