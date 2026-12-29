// The loader's own logic, without the DLL and without the game: which build is it, what does the log say, does the
// log survive a folder that refuses it, and does the real version.dll load.
#include <windows.h>

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>

#include "common.h"
#include "ds2/issues.h"
#include "loader/fault_files.h"
#include "loader/faults.h"
#include "loader/fence.h"
#include "loader/forward.h"
#include "loader/host.h"
#include "loader/identify.h"
#include "loader/log.h"
#include "loader/player_record.h"
#include "loader/player_report.h"
#include "loader/plain_sha256.h"
#include "loader/sha256.h"
#include "loader/start.h"
#include "loader/startup.h"

namespace fs = std::filesystem;
using namespace ds2vr;
using loadertest::ReadFile;
using loadertest::Require;

namespace {

constexpr char kAbc[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
constexpr char kEmpty[] = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
// 2,500,000 bytes, byte i being i % 251
constexpr char kPattern[] = "bd597bc684f3effbd30ef55f519679760ca77831d212eddc15fb862e7ffb8c8f";

const Build kBuilds[] = {{"1.0.0.1", 3, kAbc}, {"2.0.0.0", 100, kEmpty}};

// An empty folder of this run, inside the build folder.
fs::path Fresh(const char* name) {
    const fs::path folder = fs::path(loadertest::FolderOf(loadertest::PathOf(nullptr))) / "loader_unit" / name;
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder;
}

void Write(const fs::path& file, const std::string& bytes) {
    std::ofstream(file, std::ios::binary) << bytes;
}

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void IdentifyTests() {
    Require(Identify(kBuilds, 3, kAbc) == &kBuilds[0], "size and hash match the first build");
    Require(Identify(kBuilds, 100, kEmpty) == &kBuilds[1], "size and hash match the second build");
    std::string upper = kAbc;
    for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    Require(Identify(kBuilds, 3, upper) == &kBuilds[0], "the hash may be written in capitals");
    Require(Identify(kBuilds, 3, kEmpty) == nullptr, "the right size with another build's hash is unknown");
    Require(Identify(kBuilds, 4, kAbc) == nullptr, "the right hash with another size is unknown");
    Require(Identify(kBuilds, 3, "") == nullptr, "no hash is unknown");
    Require(Identify({}, 3, kAbc) == nullptr, "no builds know nothing");
    Require(SizeIsKnown(kBuilds, 100) && !SizeIsKnown(kBuilds, 101), "only a known size is worth hashing");
}

void LineTests() {
    const std::string ready = ReadyLine("DS2.exe", kBuilds[0]);
    Require(Has(ready, "ready") && Has(ready, "1.0.0.1") && Has(ready, kAbc) && Has(ready, "DS2.exe"),
            "ready line says what it found");
    const std::string unknown = UnknownLine("DS2.exe", kBuilds, 77, "");
    Require(Has(unknown, "unknown build") && Has(unknown, "1.0.0.1") && Has(unknown, "2.0.0.0") &&
                Has(unknown, "77 bytes") && Has(unknown, "Changing nothing"),
            "unknown line names the builds wanted and the size found");
    Require(!Has(unknown, "found DS2.exe with 77 bytes, SHA-256"), "no hash is claimed when none was made");
    Require(Has(UnknownLine("DS2.exe", kBuilds, 3, kEmpty), "found DS2.exe with 3 bytes, SHA-256 " + std::string(kEmpty)),
            "the hash found is shown");
    Require(Has(UnreadableLine("DS2.exe", 5), "Windows error 5"), "unreadable line carries the error");

    const std::string line = FormatLogLine({2026, 12, 6, 9, 8, 7, 5}, "a\r\nb \xc3\xa9");
    Require(line == "[2026-12-06 09:08:07.005] a  b \xc3\xa9\n", "log line: stamp, one line, UTF-8 untouched");
    Require(Utf8(L"\u00e9") == "\xc3\xa9" && Utf8(L"").empty(), "wide text becomes UTF-8");
}

void Sha256Tests(const fs::path& dir) {
    std::string hex;
    DWORD error = 0;
    std::uint64_t size = 0;
    Write(dir / "abc", "abc");
    Require(Sha256Hex((dir / "abc").c_str(), hex, error) && hex == kAbc, "SHA-256 of abc");
    Require(FileSize((dir / "abc").c_str(), size, error) && size == 3, "size of abc");
    Write(dir / "empty", "");
    Require(Sha256Hex((dir / "empty").c_str(), hex, error) && hex == kEmpty, "SHA-256 of an empty file");
    std::string big(2500000, '\0');  // more than two reads of a megabyte
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>(i % 251);
    Write(dir / "big", big);
    Require(Sha256Hex((dir / "big").c_str(), hex, error) && hex == kPattern, "SHA-256 across several reads");
    Require(!Sha256Hex((dir / "absent").c_str(), hex, error) && error == ERROR_FILE_NOT_FOUND,
            "a missing file is an error, not a hash");
    Require(!FileSize((dir / "absent").c_str(), size, error) && error == ERROR_FILE_NOT_FOUND, "a missing file has no size");
}

// The hash for the loader lock says the same as Windows', however the file is cut into reads.
void PlainSha256Tests() {
    const auto is = [](std::size_t size, std::size_t part, std::string_view hex) {
        std::vector<std::uint8_t> bytes(size);
        for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<std::uint8_t>(i * 7);
        PlainSha256 hash;
        for (std::size_t at = 0; at < size; at += part) hash.Add(std::span(bytes).subspan(at, std::min(part, size - at)));
        return hash.Is(hex);
    };
    PlainSha256 abc, empty;
    abc.Add(std::array<std::uint8_t, 3>{'a', 'b', 'c'});
    Require(abc.Is(kAbc) && empty.Is(kEmpty), "the plain SHA-256 of abc and of nothing");
    const fs::path dir = Fresh("plain");
    for (const std::size_t size : {55, 56, 63, 64, 65, 1000}) {
        std::string text(size, '\0');
        for (std::size_t i = 0; i < size; ++i) text[i] = static_cast<char>(i * 7);
        Write(dir / "file", text);
        std::string hex;
        DWORD error = 0;
        Require(Sha256Hex((dir / "file").c_str(), hex, error) && is(size, 1, hex) && is(size, 64, hex) && is(size, 37, hex),
                "the plain SHA-256 agrees with Windows at " + std::to_string(size) + " bytes");
        hex[63] = hex[63] == '0' ? '1' : '0';
        Require(!is(size, 64, hex), "and one digit more or less is another file");
    }
}

void LogTests(const fs::path& dir) {
    const fs::path folder = dir / "beside";
    fs::create_directories(folder);
    Write(folder / "ds2vr.log", std::string(500, 'x'));
    Log log;
    Require(log.Open(folder.wstring()), "the log opens");
    Require(fs::file_size(folder / "ds2vr.log") == 0, "the log starts empty at every start");
    log.Line("first \xc3\xa9");
    log.Line("second");
    const std::string seen = ReadFile((folder / "ds2vr.log").wstring());  // while still open: each line is out already
    Require(Has(seen, "first \xc3\xa9\n") && Has(seen, "second\n") && seen.compare(0, 3, "\xef\xbb\xbf") != 0,
            "lines are on disk at once, UTF-8, no byte order mark");

    Log made;
    Require(made.Open((dir / "new").wstring()) && fs::exists(dir / "new" / "ds2vr.log"), "a missing folder is made");

    // A folder that refuses (a directory stands where the file should be), and one with no parent.
    const fs::path refusing = dir / "refusing";
    fs::create_directories(refusing / "ds2vr.log");
    for (const fs::path& folder_without_log : {refusing, dir / "no" / "such" / "folder"}) {
        Log none;
        Require(!none.Open(folder_without_log.wstring()) && !none.IsOpen(), "a folder that refuses leaves the log closed");
        none.Line("ignored");  // must not crash
    }
}

int starts = 0;
bool CountingStart(Log&) { return ++starts > 0; }

void StartupTests(const fs::path& dir) {
    const fs::path exe = dir / "game.exe";
    Write(exe, "abc");
    const auto run = [&](const fs::path& file, std::span<const Build> builds, const char* name) {
        const fs::path folder = Fresh(name);
        Log log;
        log.Open(folder.wstring());
        starts = 0;
        const bool started = RunStartup(file.wstring(), builds, log, &CountingStart);
        return std::pair{started, ReadFile((folder / "ds2vr.log").wstring())};
    };
    auto [known, known_log] = run(exe, kBuilds, "run_known");
    Require(known && starts == 1, "a known build starts the mod once");
    Require(Has(known_log, "ready: game.exe is build 1.0.0.1") && !Has(known_log, "unknown"), "and says ready");

    const Build other[] = {{"3.0.0.0", 3, kEmpty}};
    auto [unknown, unknown_log] = run(exe, other, "run_unknown");
    Require(!unknown && starts == 0, "the right size with the wrong hash starts nothing");
    Require(Has(unknown_log, "unknown build: wanted 3.0.0.0") &&
                Has(unknown_log, "found game.exe with 3 bytes, SHA-256 " + std::string(kAbc)),
            "and says what it wanted and found");

    const Build other_size[] = {{"4.0.0.0", 1234, kAbc}};
    auto [sized, sized_log] = run(exe, other_size, "run_size");
    Require(!sized && starts == 0 && Has(sized_log, "found game.exe with 3 bytes."),
            "a size nobody knows is ruled out without hashing");

    auto [absent, absent_log] = run(dir / "absent.exe", kBuilds, "run_absent");
    Require(!absent && starts == 0 && Has(absent_log, "cannot read absent.exe"),
            "an executable that cannot be read starts nothing");

    // Start itself, in a program that is not the game: it must not find the game's code.
    const fs::path folder = Fresh("run_start");
    Log log;
    log.Open(folder.wstring());
    Require(!Start(log), "Start says that it did nothing");
    Require(Has(ReadFile((folder / "ds2vr.log").wstring()), "VR stays off: "), "Start steps aside where the game's code is not");
}

void ForwardTests() {
    wchar_t system[MAX_PATH];
    Require(GetSystemDirectoryW(system, MAX_PATH) > 0, "GetSystemDirectoryW");
    const RealVersion real(system);
    HMODULE module = GetModuleHandleW((std::wstring(system) + L"\\version.dll").c_str());
    Require(real.error() == 0 && module != nullptr, "the Windows version.dll loads from System32");
    for (unsigned i = 0; i < static_cast<unsigned>(Export::Count); ++i) {
        const FARPROC found = real.Find(static_cast<Export>(i));
        Require(found && found == GetProcAddress(module, kExportNames[i]), std::string("export found: ") + kExportNames[i]);
    }
    Require(static_cast<unsigned>(Export::Count) == 17, "version.dll has 17 exports");
    for (const wchar_t* folder : {L"C:\\no\\such\\folder", L"", static_cast<const wchar_t*>(nullptr)}) {
        const RealVersion missing(folder);
        Require(missing.error() != 0, "a folder without the DLL reports why");
        for (unsigned i = 0; i < static_cast<unsigned>(Export::Count); ++i) {
            Require(!missing.Find(static_cast<Export>(i)), "and offers nothing");
        }
    }
    for (unsigned i = 0; i < static_cast<unsigned>(Export::Count); ++i) {
        Require(Resolve(static_cast<Export>(i)) == real.Find(static_cast<Export>(i)),
                std::string("process-wide lookup: ") + kExportNames[i]);
    }
}


bool ReportSample(const char* request, char* answer, std::size_t size, std::string_view sample) {
    if (std::string_view(request) != "vr status") return false;
    return std::snprintf(answer, size, "%.*s", static_cast<int>(sample.size()), sample.data()) ==
           static_cast<int>(sample.size());
}

void ReportAfterBlockedRotation(bool records) {
    const auto home = Fresh(records ? "report_rotation_records" : "report_rotation_off");
    constexpr live::Mod first{
        [](const live::Host&, char*, std::size_t) { return true; }, [] {},
        [](const char* request, char* answer, std::size_t size) {
            return ReportSample(request, answer, size,
                R"({"state":"eyes","pairs":101,"arms_log":{"poses":[[0,0,0,[0,0,0],null,[91001,91002,91003]]]}})");
        }
    };
    constexpr live::Mod second{
        [](const live::Host&, char*, std::size_t) { return true; }, [] {},
        [](const char* request, char* answer, std::size_t size) {
            return ReportSample(request, answer, size,
                R"({"state":"eyes","pairs":202,"arms_log":{"poses":[[0,0,0,[0,0,0],null,[92001,92002,92003]]]}})");
        }
    };
    const auto report = [&](const ReportOptions& options) { return ReadFile(PlayerReport(home, home, options).wstring()); };
    constexpr char old_hands[] = "[91001,91002,91003]";
    constexpr char new_hands[] = "[92001,92002,92003]";
    auto& issues = ds2::PlayerIssues();
    std::string why;

    Require(SetRecordMode(home, 2), "fixture: enable recording for session A");
    {
        Log log;
        Require(log.Open(home.wstring()), "fixture: open the short log for A");
        Host host(log, log.folder(), {}, {});
        PlayerRecord record(host);
        Require(host.Change({&first, nullptr, 1, {}}, why), "fixture: activate fake status A");
        issues.Mark(777);  // Same entry point as the player's panel.
        record.Tend();
        Require(host.TurnOff(why), "fixture: end fake status A");
    }
    const auto archive_a = report({"", true, false});
    Require(Has(archive_a, old_hands) && Has(archive_a, "Recording part containing the last mark"),
            "fixture: A has a valid mark receipt and hands when requested");

    const auto older_log = home / "ds2vr.2.log";
    Write(older_log, "older session\n");
    const HANDLE locked = CreateFileW(older_log.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(locked != INVALID_HANDLE_VALUE, "fixture: deny renaming an older short log during the start of B");
    Require(SetRecordMode(home, records ? 2u : 0u), "fixture: choose whether B records");
    issues.count = 0;  // Each real session is a separate process.
    issues.marked = 0;
    {
        Log log;
        Require(!log.Open(home.wstring()) && log.folder() == home.wstring(), "fixture: B starts without a short log");
        Host host(log, log.folder(), {}, {});
        PlayerRecord record(host);
        Require(host.Change({&second, nullptr, 1, {}}, why), "fixture: activate fake status B");
        record.Tend();
        Require(host.TurnOff(why), "fixture: end fake status B");
    }
    CloseHandle(locked);

    std::wstring current;
    unsigned a_parts = 0, b_parts = 0;
    for (const auto& file : fs::directory_iterator(home)) {
        const auto part = file.path().filename().wstring();
        const auto session = RecordingSession(part);
        if (session.empty()) continue;
        const auto data = ReadFile(file.path().wstring());
        if (Has(data, old_hands)) ++a_parts;
        if (Has(data, new_hands)) { ++b_parts; current = session; }
    }
    Require(a_parts == 1 && b_parts == (records ? 1u : 0u), "fixture: A is preserved and only opted-in B has a part");
    if (records) {
        const auto panel = report({"", false, false, current});
        Require(Has(panel, R"("pairs": 202)") && !Has(panel, old_hands) && !Has(panel, new_hands),
                "panel export already selects B and strips hands");
    }

    const auto launcher = report({"", true, false});
    const bool earlier = Has(launcher, old_hands) || Has(launcher, "Recording part containing the last mark");
    if (records) {
        Require(!earlier && Has(launcher, new_hands) && Has(launcher, R"("pairs": 202)"),
                "launcher hands opt-in must select B after a failed short-log rotation");
    } else {
        Require(!earlier && !Has(launcher, "headset.jsonl"),
                "a stopped recording in B must not fall back to A even with hands checked");
    }
}

void PlayerTrackingLog() {
    const auto home = Fresh("player_tracking_log");
    Log log;
    Require(log.Open(home.wstring()), "open the player's short log in the fake profile");
    Host host(log, home.wstring(), {}, {});
    PlayerRecord record(host);
    record.Display(R"({"display_period_ns":11111111,"tracked_controllers":2})");
    record.Display(R"({"display_period_ns":11111111,"tracked_controllers":1.5})");
    record.Display(R"({"display_period_ns":0,"tracked_controllers":0})");
    const auto path = home / "ds2vr.log";
    const auto initial = ReadFile(path.wstring());
    Require(Has(initial, "tracked controllers 2") && !Has(initial, "tracked controllers 1") &&
            !Has(initial, "tracked controllers 0"), "ignore fractional counts and inactive display samples");
    for (const char* status : {
        R"({"display_period_ns":11111111,"tracked_controllers":1})",
        R"({"display_period_ns":11111111,"tracked_controllers":1})",
        R"({"display_period_ns":11111111,"tracked_controllers":2})",
        R"({"display_period_ns":11111111,"tracked_controllers":2})"
    }) record.Display(status);
    const auto check = [](const std::string& text) {
        const auto first = text.find("tracked controllers 2");
        const auto lost = text.find("tracked controllers 1", first + 1);
        const auto recovered = text.find("tracked controllers 2", lost + 1);
        Require(first != text.npos && lost != text.npos && recovered != text.npos &&
                text.find("tracked controllers", first + 1) == lost &&
                text.find("tracked controllers", recovered + 1) == text.npos &&
                text.find("tracked controllers", lost + 1) == recovered && !Has(text, "tracked controllers 0"),
                "log the drop and recovery once each, without counting fractional or inactive samples");
    };
    check(ReadFile(path.wstring()));
    // A waiting runtime may still expose its old period. Invalidate the reading
    // once and report the same frequency again on a successful reconnection.
    record.Display(R"({"state":"waiting","display_period_ns":11111111,"tracked_controllers":0})");
    record.Display(R"({"state":"off","display_period_ns":11111111,"tracked_controllers":0})");
    record.Display(R"({"state":"screen","display_period_ns":11111111,"tracked_controllers":2})");
    record.Display(R"({"state":"screen","display_period_ns":12500000,"tracked_controllers":2})");
    const auto log_text = ReadFile(path.wstring());
    const auto before = log_text.find("display Hz 90", initial.size());
    const auto blank = log_text.find("display Hz 0", before);
    const auto again = log_text.find("display Hz 90", blank);
    Require(before != log_text.npos && blank != log_text.npos && again != log_text.npos &&
            log_text.find("display Hz 0", blank + 1) == log_text.npos &&
            log_text.find("display Hz 80", again) != log_text.npos,
            "clear a disconnected headset once, report reconnect and change to 80 Hz");
    const auto report = ReadFile(PlayerReport(home, home, {}).wstring());
    check(report);
    Require(!Has(report, "headset.jsonl"), "the tracking transition is visible with detailed recording off");
}

void PlayerFaultTests() {
    const auto home = Fresh("player_fault_controls");
    const auto directory = home / "faults";
    constexpr DWORD code = 0xe0001337;
    constexpr ULONG_PTR omitted = 0x7788778899442211;
    struct SyntheticException { DWORD code; ULONG_PTR argument; };
    SyntheticException event{code, omitted};
    SaveFaults(home, FaultMode::Control);
    const auto take = [&] {
        Fault fault;
        Require(!Fence([](void* data) {
                    const auto& sample = *static_cast<const SyntheticException*>(data);
                    RaiseException(sample.code, 0, 1, &sample.argument);
                }, &event, fault) && fault.code == code && fault.thread == GetCurrentThreadId(),
                "record a contained exception in the player mode");
        auto text = LastPlayerFault(home);
        Require(!text.empty(), "player fault note exists");
        return text.replace_extension(fault_files::kControlExtension);
    };

    const auto old = take();
    const auto recent = take();
    Require(recent != old && fs::exists(old) && fs::exists(recent), "each fault has its own compact control file");
    auto dump = recent;
    Require(!fs::exists(dump.replace_extension(".dmp")), "player mode writes no minidump");
    const auto bytes = ReadFile(recent.wstring());
    fault_files::ControlFile record{};
    Require(bytes.size() == sizeof record && bytes.size() == 56, "only the compact player fault data reached disk");
    std::memcpy(&record, bytes.data(), sizeof record);
    const auto key = fault_files::ControlKeyOf(recent.filename().replace_extension(".txt").native());
    Require(record.tag == fault_files::kControlFileTag && record.time == key.time && record.process == GetCurrentProcessId() &&
            record.thread == GetCurrentThreadId() && record.exception == code && !record.reserved &&
            record.registers.instruction && record.registers.stack, "the sidecar records its own cause and the five control fields");
    Require(!Has(bytes, {reinterpret_cast<const char*>(&omitted), sizeof omitted}),
            "the additional exception argument was not captured");
    const auto export_zip = [&](bool consent) {
        return ReadFile(PlayerReport(home, home, {"", false, consent}).wstring());
    };
    const auto omitted_zip = export_zip(false);
    Require(Has(omitted_zip, "exception 0xe0001337") && !Has(omitted_zip, "context-x64.bin"),
            "a normal report keeps the cause without exporting the control context");
    CONTEXT expected;
    std::memset(&expected, 0, sizeof expected);
    expected.ContextFlags = CONTEXT_CONTROL;
    expected.Rip = record.registers.instruction;
    expected.Rsp = record.registers.stack;
    expected.EFlags = record.registers.flags;
    expected.SegCs = record.registers.code_segment;
    expected.SegSs = record.registers.stack_segment;
    const auto included = export_zip(true);
    Require(Has(included, "context-x64.bin") && Has(included, {reinterpret_cast<const char*>(&expected), sizeof expected}),
            "consent exports a native CONTEXT, with only control values and all other bytes zero");

    const HANDLE lock = CreateFileW(recent.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(lock != INVALID_HANDLE_VALUE, "lock the latest sidecar");
    Require(!Has(export_zip(true), "context-x64.bin"), "a locked sidecar does not get exported");
    CloseHandle(lock);
    Write(recent, ReadFile(old.wstring()));
    Require(!Has(export_zip(true), "context-x64.bin"), "matching thread and code alone cannot borrow a different fault's context");
    Write(recent, bytes + "unrelated");
    Require(!Has(export_zip(true), "context-x64.bin"), "bytes beyond the exact control format are rejected");
    fs::remove(recent);
    const auto alias = home / "alias.ctx";
    Write(alias, bytes);
    fs::create_hard_link(alias, recent);
    Require(!Has(export_zip(true), "context-x64.bin"), "a hard-link alias cannot be exported");
    fs::remove(recent);
    if (CreateSymbolicLinkW(recent.c_str(), alias.c_str(), 0x2)) {
        Require(!Has(export_zip(true), "context-x64.bin"), "a reparse alias cannot be exported");
        fs::remove(recent);
    }
    Write(recent, bytes);

    const HANDLE oldest = CreateFileW(old.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(oldest != INVALID_HANDLE_VALUE, "hold the oldest control attachment through rotation");
    for (unsigned i = 0; i < 5; ++i) take();
    auto old_text = old;
    Require(fs::exists(old) && fs::exists(old_text.replace_extension(".txt")), "rotation retains the receipt of a locked sidecar");
    CloseHandle(oldest);
    take();
    Require(!fs::exists(old) && !fs::exists(old_text), "the old control pair can be pruned after its lock is released");
    unsigned controls = 0;
    for (const auto& entry : fs::directory_iterator(directory)) {
        Require(entry.path().extension() == L".ctx" || entry.path().extension() == L".txt",
                "only player fault cause and bounded context are retained");
        controls += entry.path().extension() == L".ctx";
    }
    Require(controls == 5 && fault_files::Reports(directory).size() == 5, "keep the five latest control pairs");
    ReportTo(nullptr);
}

}  // namespace

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (argc == 2) {
        const std::string_view test = argv[1];
        Require(test == "--report-rotation-off" || test == "--report-rotation-records", "known fixture");
        ReportAfterBlockedRotation(test == "--report-rotation-records");
        return 0;
    }
    Require(argc == 1, "expected no arguments or one fixture");
    IdentifyTests();
    LineTests();
    const fs::path dir = Fresh("unit");
    Sha256Tests(dir);
    PlainSha256Tests();
    LogTests(dir);
    StartupTests(dir);
    ForwardTests();
    PlayerTrackingLog();
    PlayerFaultTests();
    std::cout << "[PASS] The loader identifies builds, writes its log and finds the real version.dll.\n";
    return 0;
}
