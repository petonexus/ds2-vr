// Local reports use real ZIP, log rotation and filtering with invented logs, poses and a synthetic minidump.
#include "common.h"

#include <dbghelp.h>

#include <array>
#include <filesystem>
#include <stdexcept>

#include "ds2/issues.h"
#include "loader/fault_files.h"
#include "loader/log.h"
#include "loader/player_record.h"
#include "loader/player_fields.h"
#include "loader/player_history.h"
#include "loader/player_report.h"
#include "loader/report_zip.h"

namespace fs = std::filesystem;
using loadertest::Require;

namespace {

void Write(const fs::path& file, std::string_view data) {
    std::ofstream stream(file, std::ios::binary);
    stream << data;
    Require(stream.good(), "fixture write");
}

void Minidump(const fs::path& file, DWORD thread = 123, DWORD code = 0xc0000005) {
    MINIDUMP_HEADER header{};
    header.Signature = MINIDUMP_SIGNATURE;
    header.NumberOfStreams = 1;
    header.StreamDirectoryRva = sizeof header;
    MINIDUMP_DIRECTORY entry{};
    entry.StreamType = ExceptionStream;
    MINIDUMP_EXCEPTION_STREAM fault{};
    fault.ThreadId = thread;
    fault.ExceptionRecord.ExceptionCode = code;
    entry.Location = {sizeof fault, sizeof header + sizeof entry};
    CONTEXT context{};
    fault.ThreadContext = {sizeof context, sizeof header + sizeof entry + sizeof fault};
    context.ContextFlags = CONTEXT_FULL;
    context.Rip = 0x1111222233334444;
    context.Rsp = 0x0000000000fedcba;
    context.Rax = 0x5555666677778888;
    std::ofstream out(file, std::ios::binary);
    const auto append = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof value); };
    append(header);
    append(entry);
    append(fault);
    append(context);
    out << "C:\\Users\\PrivateName\\StackData 76561198234567890";
    Require(out.good(), "synthetic dump");
}

void PrivateDataGuard(const fs::path& root) {
    const auto description = ds2vr::PrivateDescription(
        "Tracking stalls\n  \"AccountName\"   \"SampleLogin\"\n\"PersonaName\" \"SamplePersona\"\n"
        "{\"username\":\"SampleUser\"}\n[client] account_name = SampleHandle\nI can see the name of the menu",
        L"test-windows", L"test-home");
    const bool aliases = description.find("Sample") != description.npos || !description.starts_with("Tracking stalls") ||
                         !description.ends_with("I can see the name of the menu\r\n");
    const auto split = ds2vr::PrivateDescription(
        "Left grip\nLogin:  \r\n \t\r\n  SampleLogin\r\nA stalled frame\n"
        "  \"AccountName\":\n  \"SampleUser\",\nHead tracking\n"
        "  \"PersonaName\"\r\n  \"SamplePersona\"\r\nRight grip\n"
        "Conta = 'Sample\r\nSampleMore'\r\nRecentered\n"
        "nickname =\n\"Sample\nSampleExtra\nSampleTail\"\nAfter a pause\n"
        "username: \"\"\nNo delay\nSteam:\nSampleHandle\nThe word \"name\"\n"
        "{\"Steam\":\"first\",\"Login\":\n\"SampleSecond\"}\nStill tracking\n"
        "{\"AccountName\":\r\n\"SampleFirst\",\"PersonaName\":\r\n\"SampleAgain\"}\r\n"
        "user=\"SampleA\nSampleB\", \"login\":\n\"SampleLast\"\nBack in VR",
        L"test-windows", L"test-home");
    Require(split.find("Sample") == split.npos, "identity values on following lines stay private");
    for (const char* note : {"Left grip", "A stalled frame", "Head tracking", "Right grip", "Recentered",
                             "After a pause", "No delay", "The word \"name\"", "Still tracking", "Back in VR"})
        Require(split.find(note) != split.npos, "a split private field ends before the next diagnostic");
    // An ordinary reader can block retirement of a valid dump without locking its text file.
    const auto folder = root / "blocked-dump";
    Require(fs::create_directory(folder), "new private dump fixture");
    const auto name = [&](int i, const char* ext) {
        return folder / ("fault-1340000000000000" + std::to_string(i) + "-42" + ext);
    };
    for (int i = 10; i <= 15; ++i) {
        Write(name(i, ".txt"), "thread 123 exception 0xc0000005\r\n");
        Minidump(name(i, ".dmp"));
    }
    const auto dump = name(10, ".dmp"), text = name(10, ".txt");
    const auto reader = CreateFileW(dump.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(reader != INVALID_HANDLE_VALUE, "hold only the oldest owned minidump");
    ds2vr::fault_files::Prune(folder);
    const bool orphan = !fs::exists(text) || !fs::exists(dump);
    CloseHandle(reader);
    ds2vr::fault_files::Prune(folder);
    const bool stale = fs::exists(text) || fs::exists(dump) || ds2vr::fault_files::Reports(folder).size() != 5;
    Require(!aliases && !orphan && !stale, std::string("report privacy:") +
            (aliases ? " pasted account name visible" : "") + (orphan ? " locked dump orphaned" : "") +
            (stale ? " dump left after retry" : ""));
}

void Retention(const fs::path& root) {
    const auto folder = root / "faults";
    Require(fs::create_directory(folder), "fresh fault directory");
    const auto name = [&](int suffix, const char* extension) {
        return folder / ("fault-1340000000000000" + std::to_string(suffix) + "-42" + extension);
    };
    for (int i = 11; i <= 19; ++i) {
        Write(name(i, ".txt"), "thread 123 exception 0xc0000005\r\n");
        Minidump(name(i, ".dmp"));
    }
    Write(name(11, ".dmp"), "unrelated");
    Minidump(name(13, ".dmp"), 456);
    Minidump(name(14, ".dmp"), 123, 0x80000003);
    Write(name(10, ".txt"), "private note");
    Minidump(name(10, ".dmp"));
    Write(folder / "fault-00-notes.txt", "other text");
    Write(folder / "fault-00-notes.dmp", "other data");
    Write(folder / "fault-notes.txt", "unrelated");
    const auto linked = folder / "fault-134000000000000001-42.txt";
    Write(root / "unrelated-fixture", "thread 123 exception 0xc0000005\r\n");
    fs::create_hard_link(root / "unrelated-fixture", linked);
    const auto indirect = root / "indirect";
    bool isolated = true;
    if (CreateSymbolicLinkW(indirect.c_str(), folder.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        isolated = ds2vr::fault_files::Reports(indirect).empty();
        Require(RemoveDirectoryW(indirect.c_str()) != FALSE, "remove only the test link");
    }
    ds2vr::fault_files::Prune(folder);
    Require(isolated && fs::exists(folder / "fault-00-notes.txt") && fs::exists(folder / "fault-00-notes.dmp") &&
            fs::exists(name(10, ".txt")) && fs::exists(name(10, ".dmp")) && fs::exists(name(11, ".dmp")) &&
            fs::exists(name(13, ".dmp")) && fs::exists(name(14, ".dmp")) && fs::exists(linked),
            "fault rotation must preserve unrelated files and skip links");
    Require(!fs::exists(name(11, ".txt")) && !fs::exists(name(12, ".txt")) && !fs::exists(name(12, ".dmp")),
            "retire the oldest owned files only");
    for (int i = 15; i <= 19; ++i) Require(fs::exists(name(i, ".txt")) && fs::exists(name(i, ".dmp")), "keep five reports");
}

void Rotate(const fs::path& home) {
    for (int i = 1; i <= 7; ++i) {
        ds2vr::Log log;
        Require(log.Open(home.wstring()), "log open");
        log.Line("problem marked " + std::to_string(i) + " at tick " + std::to_string(1000 * i));
        log.Line("VR is eyes C:\\Users\\PrivateName\\game");
        log.Line("display Hz 90");
        log.Line("tracked controllers 2");
        log.Line("stereo startup tracked");
        log.Line("stereo startup requested");
        log.Line("stereo startup retry");
        log.Line("stereo startup submitted PrivateName");
        log.Line("stereo startup unknown");
        log.Line("stereo issue start dynamic 4050");
        log.Line("stereo issue return profile 8150 PrivateName");
        log.Line("stereo recovered");
        log.Line("both eyes share one DLSS: the game's picture has no room for an eye");
        log.Line("both eyes share one DLSS: the game's picture has no room for an eye PrivateName");
        log.Line("fsr stopped restore PrivateName");
        log.Line("fsr stopped unknown");
        log.Line("FSR refused: memory or context settings");
        log.Line("VR is failed: VR stopped. Missing AMD FSR images. PrivateName");
        log.Line("fsr stopped memory");
        log.Line("stereo startup acquired");
        log.Line("stereo recovered");
        log.Line("generated frames: pairs 123, made 246, plain 1");
        log.Line("display Hz 90 account 8234567");
        log.Line("ready: private 76561198234567890");
    }
    for (int i = 0; i < 5; ++i) {
        const auto path = home / (i ? "ds2vr." + std::to_string(i) + ".log" : "ds2vr.log");
        Require(loadertest::ReadFile(path.wstring()).find("problem marked " + std::to_string(7 - i)) != std::string::npos,
                "kept newest five in order");
    }
    Require(!fs::exists(home / "ds2vr.5.log"), "only five files");
}

void BlockedRotation(const fs::path& root) {
    const auto home = root / "rotation-blocked";
    Require(fs::create_directory(home), "profile folder");
    const auto fit = home / "fit.json";
    const auto settings = R"({"version":4,"player_picture":1})";
    Write(fit, settings);
    Require(ds2vr::SetRecordMode(home, 2), "enable persistent recording in the fixture");
    std::array<fs::path, 5> logs;
    for (std::size_t i = 0; i < logs.size(); ++i) {
        logs[i] = home / (i ? "ds2vr." + std::to_string(i) + ".log" : "ds2vr.log");
        Write(logs[i], "old session " + std::to_string(i));
    }
    const auto held = CreateFileW(logs[2].c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Require(held != INVALID_HANDLE_VALUE, "another reader blocks an intermediate move");
    ds2vr::Log failed;
    Require(!failed.Open(home.wstring()) && !failed.IsOpen() && failed.path().empty() && failed.folder() == home.wstring(),
            "the log fails while the host still has its settings and recording folder");
    CloseHandle(held);
    for (std::size_t i = 0; i < logs.size(); ++i)
        Require(loadertest::ReadFile(logs[i].wstring()) == "old session " + std::to_string(i), "each prior log is preserved in place");
    ds2::Issues menu;
    bool unavailable = false;
    const auto mode = ds2vr::RecordMode(failed.folder(), true, &unavailable);
    bool persistent = mode == 2;
    menu.ReadRecording(mode, unavailable);
    Require(menu.record == ds2::Issues::Mode::Always, "recording starts with the existing preference");
    menu.StepRecording(false);
    Require(menu.ApplyRecording(persistent, [&](unsigned setting) { return ds2vr::SetRecordMode(failed.folder(), setting); }) ==
            ds2::Issues::Mode::Session && !persistent && !fs::exists(home / "record-next"),
            "the panel can cancel recording in later sessions without a short log");
    Require(loadertest::ReadFile(fit.wstring()) == settings, "the prior profile is untouched");
    Require(failed.Open(home.wstring()), "rotation can be retried once the reader goes away");
    failed.Line("new session");
    ds2vr::Log concurrent;
    Require(!concurrent.Open(home.wstring()), "a second active logger cannot rotate this session");
    Require(loadertest::ReadFile(logs[0].wstring()).find("new session") != std::string::npos &&
            loadertest::ReadFile(logs[4].wstring()) == "old session 3", "only the successful rotation retires the oldest log");
}

void Filter() {
    const auto text = ds2vr::PrivateDescription("Área bloqueada ao virar\nÓsCAR\nC:\\Users\\private\\a\nConta 76561198234567890\n"
                                                 "xiProfilexi\nSTEAM_1:1:123\n[U:1:543]\nsem placa", L"óscar", L"profile");
    Require(text.starts_with("Área bloqueada ao virar") && text.find("sem placa") != text.npos, "keep the description");
    for (const char* secret : {"ÓsCAR", "private", "Profile", "765611", "STEAM", "[U:"})
        Require(text.find(secret) == text.npos, "private text hidden");
    const auto labels = ds2vr::PrivateDescription(
        "Tracking pauses on the right\n  aCcOuNt: DemoAlias\nUsUáRiO  = LocalAlias\nNoMe: PersonAlias\n"
        "nAmE = DisplayAlias\nLogin: LoginAlias\nI can see the name of the menu", L"samplewindows", L"sampleprofile");
    Require(labels.starts_with("Tracking pauses on the right\r\n[…]") &&
            labels.ends_with("I can see the name of the menu\r\n"), "redaction leaves the problem description around identity lines");
    for (const auto* alias : {"DemoAlias", "LocalAlias", "PersonAlias", "DisplayAlias", "LoginAlias"})
        Require(labels.find(alias) == labels.npos, "labelled aliases are removed, regardless of case");
    Require(ds2vr::PrivateDescription("account", L"").empty() &&
            ds2vr::PrivateDescription(std::string(8193, 'a'), L"user").empty() &&
            ds2vr::PrivateDescription("\xff", L"user").empty(), "unsafe free text discarded");
    Require(ds2vr::PrivateSample("broken", false).empty() && ds2vr::PrivateSample("[]", true).empty(), "invalid samples skipped");
    const auto credentials = ds2vr::PrivateDescription(
        "Head tracking stable\nobs_password = 'HiddenObs'\nX-DS2VR: HiddenPage\n"
        "x-launcher-token: HiddenDev\r\nAuthorization: Bearer HiddenAuth\n"
        "Senha:\nHiddenLocal\n{\"token\":\"HiddenStart\nHiddenFinish\",\"password\":\n\"HiddenOther\"}\n"
        "Server_password = HiddenServer\nCookie: id=HiddenCookie\nThe token expired\n"
        "A senha não foi solicitada\nPassword prompt on screen\nAuthorization failed\nBack in VR",
        L"test-windows", L"test-home");
    Require(credentials.find("Hidden") == credentials.npos, "pasted credentials and launcher headers stay private");
    for (const char* note : {"Head tracking stable", "The token expired", "A senha não foi solicitada",
                             "Password prompt on screen", "Authorization failed", "Back in VR"})
        Require(credentials.find(note) != credentials.npos, "do not remove diagnostics about a credential prompt");
    for (const bool hands : {false, true}) {
        for (const char* foreign : {R"({"checkout":"dev","pairs":18,"arms_log":{"poses":[[[1,2,3]]]}})",
                                    R"({"checkout":"player","pairs":18,"checkout":"local-worktree"})",
                                    R"({"checkout":null,"pairs":18})"})
            Require(ds2vr::PrivateSample(foreign, hands).empty(), "a non-player sample cannot supply a report");
        for (const char* own : {R"({"checkout":"player","pairs":18})", R"({"pairs":18})"})
            Require(ds2vr::PrivateSample(own, hands).find(R"("pairs")") != std::string::npos,
                    "keep the player's counters, including recordings before the checkout field");
    }
    Require(ds2vr::PlayerRecord::limit == 200'000'000, "decimal 200 MB");
    ds2::Issues pending;
    const auto before = pending.count.load();
    pending.Mark(1234);
    Require(pending.count == 1 && pending.marked == 1234, "one problem mark");
    pending.Request();
    const auto version = pending.version.load();
    pending.Request();
    Require(pending.version == version && pending.report == ds2::Issues::Result::Queued, "one queued export");
    Require(!pending.StartReport(before) && pending.report == ds2::Issues::Result::Queued, "wait for the latest mark to reach the log");
    Require(pending.StartReport(1) && !pending.StartReport(1), "one export after the mark has been logged");
    pending.Request();
    Require(pending.report == ds2::Issues::Result::Writing, "no second request while writing");
    pending.report = ds2::Issues::Result::Saved;
    pending.Request();
    Require(pending.report == ds2::Issues::Result::Queued, "can request another report afterwards");
}

void RecordingMenu(const fs::path& root) {
    using Mode = ds2::Issues::Mode;
    const auto home = root / "recording-menu";
    Require(fs::create_directory(home) && ds2vr::SetRecordMode(home, 2), "temporary opt-in");
    const auto path = home / "record-next";
    ds2::Issues menu;
    bool persistent = false, failed{};
    const auto load = [&] {
        const auto mode = ds2vr::RecordMode(home, true, &failed);
        persistent = mode == 2;
        menu.ReadRecording(mode, failed);
    };
    const auto apply = [&] {
        return menu.ApplyRecording(persistent, [&](unsigned mode) { return ds2vr::SetRecordMode(home, mode); });
    };
    menu.StepRecording(true);
    Require(menu.record == Mode::Reading, "a pending read cannot accept clicks or look disabled");
    load();
    Require(menu.record == Mode::Always && persistent, "the panel picked up the persistent preference");
    menu.StepRecording(false);
    menu.StepRecording(true);
    Require(menu.record == Mode::SaveSession && fs::exists(path), "a pending opt-out waits for the host and ignores a second click");
    Require(apply() == Mode::Session && !persistent && !fs::exists(path), "2 to 1 stops future sessions only");
    menu.StepRecording(true);
    Require(menu.record == Mode::SaveAlways && !fs::exists(path), "persistence is not indicated until confirmed");
    Require(apply() == Mode::Always && persistent && ds2vr::RecordMode(home, false) == 2, "1 to 2 restores the preference");

    const HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(lock != INVALID_HANDLE_VALUE, "hold the temporary preference");
    menu.StepRecording(false);
    Require(apply() == Mode::FailedAlways && persistent, "a failed deletion preserves the next-session warning");
    menu.StepRecording(true);
    Require(menu.record == Mode::FailedAlways, "a failed writer cannot be restarted");
    load();
    Require(failed && menu.record == Mode::Unknown, "an unreadable preference cannot be shown as off");
    menu.StepRecording(false);
    Require(menu.record == Mode::Stopping && apply() == Mode::Unknown, "an unconfirmed stop can be retried");
    CloseHandle(lock);
    menu.StepRecording(false);
    Require(apply() == Mode::Stopped && !fs::exists(path), "the player can opt out after a failed read");

    Require(ds2vr::SetRecordMode(home, 2), "next session");
    load();
    menu.StepRecording(false);
    menu.Failed(true);
    Require(menu.record == Mode::Stopping && apply() == Mode::Stopped && !fs::exists(path),
            "a sample failure cannot discard a simultaneous opt-out");
}

void RecoverPreference(const fs::path& root) {
    using namespace ds2vr;
    using Mode = ds2::Issues::Mode;
    const auto home = root / "recover-recording";
    Require(fs::create_directory(home), "temporary recording folder");
    const auto path = home / "record-next";
    const auto copies = [&](std::string_view text) {
        unsigned count = 0;
        for (const auto& entry : fs::directory_iterator(home)) {
            const auto& file = entry.path();
            if (file.filename().wstring().starts_with(L"record-next-") && file.extension() == ".bak" &&
                loadertest::ReadFile(file.wstring()) == text) ++count;
        }
        return count;
    };
    Write(path, "unrelated notes");
    bool failed = false, persistent = false;
    const auto before = RecordMode(home, true, &failed);
    ds2::Issues menu;
    menu.ReadRecording(before, failed);
    Require(menu.record == Mode::Unknown && loadertest::ReadFile(path.wstring()) == "unrelated notes" &&
            !copies("unrelated notes"), "reading a foreign preference leaves it alone");
    menu.StepRecording(false);
    const auto stopped = menu.ApplyRecording(persistent, [&](unsigned mode) { return SetRecordMode(home, mode); });
    Require(stopped == Mode::Stopped && !fs::exists(path) && copies("unrelated notes") == 1,
            "explicit stop preserves an unrecognised recording marker beside the preference");
    Write(path, "x");
    Require(SetRecordMode(home, 2) && RecordMode(home, true) == 2 && copies("x") == 1 && copies("unrelated notes") == 1,
            "enabling from the launcher keeps an invalid single byte and the previous backup");
    Require(SetRecordMode(home, 1) && RecordMode(home, true) == 1 && !fs::exists(path) &&
            !copies("1") && !copies("2"), "valid changes still consume one session without backups");
    Write(home / "unrelated", "2");
    fs::create_hard_link(home / "unrelated", path);
    Require(!SetRecordMode(home, 0) && !SetRecordMode(home, 1) && fs::equivalent(home / "unrelated", path) &&
            loadertest::ReadFile(path.wstring()) == "2", "a link is never renamed, edited or removed");
}

void History(const fs::path& root) {
    using namespace ds2vr;
    const auto home = root / "sessions";
    fs::create_directory(home);
    Write(home / "headset.jsonl", "old\n");
    Write(home / "previous.jsonl", "older\n");
    Require(LastRecording(home) == home / "headset.jsonl", "legacy report source");
    Require(RecordMode(home, true) == 0, "off by default");
    Require(SetRecordMode(home, 1) && RecordMode(home, false) == 1, "launcher can read a one-shot request");
    const auto path = home / "record-next";
    const HANDLE claim = CreateFileW(path.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(claim != INVALID_HANDLE_VALUE, "one-shot consent can be claimed");
    const auto shown = RecordMode(home, false);
    bool refused{};
    const auto other = RecordMode(home, true, &refused);
    CloseHandle(claim);
    Require(shown == 1 && other == 0 && refused, "a launcher refresh shares a pending claim, a second game cannot take it");
    const HANDLE view = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(view != INVALID_HANDLE_VALUE, "launcher view");
    const auto taken = RecordMode(home, true, &refused);
    CloseHandle(view);
    Require(taken == 1 && !refused && RecordMode(home, true) == 0, "consume exactly once during launcher refresh");
    Require(SetRecordMode(home, 2) && RecordMode(home, true) == 2 && RecordMode(home, true) == 2, "persistent opt-in");
    Require(SetRecordMode(home, 0) && RecordMode(home, true) == 0, "can turn off persistence");
    Write(home / "record-next", "unrecognized");
    Require(RecordMode(home, true) == 0, "invalid consent stays off");
    PlayerHistory first(home, 8);
    Require(first.Append("one\n"), "start recording");
    const auto a = first.Current();
    Require(first.Append("two\n") && a == first.Current() && fs::file_size(a) == 8, "exactly full");
    Require(first.Append("three\n") && a != first.Current(), "next complete line in a new part");
    const auto b = first.Current();
    Require(LastRecording(home) == b && !first.Append("oversized\n") && first.Current() == b, "report picks last valid part");
    PlayerHistory second(home, 8);
    Require(second.Append("four\n") && second.Current() != b && LastRecording(home) == second.Current(), "new session starts a new file");
    Require(loadertest::ReadFile(a.wstring()) == "one\ntwo\n" && loadertest::ReadFile(b.wstring()) == "three\n", "previous parts kept");
    Require(loadertest::ReadFile((home / "headset.jsonl").wstring()) == "old\n" &&
            loadertest::ReadFile((home / "previous.jsonl").wstring()) == "older\n", "previous sessions never rotated away");
    Write(second.Current(), "do not append here");
    Require(!second.Append("a\n"), "a changed file is never resumed");
}

void InterruptedReceipt(const fs::path& root) {
    using namespace ds2vr;
    const auto home = root / "session-receipt";
    Require(fs::create_directory(home), "new session folder");
    const auto marker = home / "record-session";
    const auto report = [&] { return loadertest::ReadFile(PlayerReport(home, home, {"", true, false}).wstring()); };
    const auto omitted = [&] {
        const auto text = report();
        return text.find("headset.jsonl") == text.npos && text.find("Session unverified") != text.npos;
    };
    PlayerHistory first(home);
    Require(first.BeginSession() && first.Append("{\"pairs\":123}\n"), "set a confirmed previous session");
    Require(report().find("headset.jsonl") != std::string::npos, "confirmed session can be reported without a log");
    const HANDLE lock = CreateFileW(marker.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(lock != INVALID_HANDLE_VALUE && omitted(), "locked receipt prevents fallback");
    PlayerHistory stalled(home);
    Require(!stalled.BeginSession() && stalled.Append("{\"pairs\":456}\n"), "session data survives a blocked receipt");
    CloseHandle(lock);
    Require(omitted() && fs::exists(first.Current()) && fs::exists(stalled.Current()),
            "pending receipt still rejects yesterday's hands once the old receipt unlocks");
    PlayerHistory next(home);
    Require(next.BeginSession() && ReportSession(home) == next.Session() && report().find("headset.jsonl") == std::string::npos,
            "a fresh session with recording off retires the abandoned receipt");
    Write(marker, "unrecognised");
    Require(omitted(), "an unknown receipt cannot select a recording");
    Write(home / "record-session.pending", "");
    PlayerHistory recovered(home);
    Require(recovered.BeginSession() && ReportSession(home) == recovered.Session(), "recover an interrupted receipt");
    unsigned preserved = 0;
    for (const auto& entry : fs::directory_iterator(home))
        if (entry.path().extension() == ".bak" && loadertest::ReadFile(entry.path().wstring()) == "unrecognised") ++preserved;
    Require(preserved == 1 && !fs::exists(home / "record-session.pending"), "archive unknown bytes before recovery");
    const auto target = home / "unrelated";
    Write(target, "never touch");
    fs::remove(marker);
    fs::create_hard_link(target, marker);
    Require(!recovered.BeginSession() && omitted() && loadertest::ReadFile(target.wstring()) == "never touch",
            "a linked receipt is neither modified nor trusted");
}

void MarkedRecording(const fs::path& root) {
    using namespace ds2vr;
    const auto home = root / "marked-recording";
    Require(fs::create_directory(home), "new marked recording directory");
    const auto session = [](const fs::path& part) {
        auto key = part.stem().string();
        key.resize(key.size() - 7);  // Remove the six-digit part number and its hyphen.
        return key;
    };
    const auto receipt = [](Log& log, const fs::path& part, std::size_t offset, std::size_t length) {
        const auto file = CreateFileW(part.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        Require(file != INVALID_HANDLE_VALUE, "open the fixture part for its file identity");
        BY_HANDLE_FILE_INFORMATION info{};
        const bool found = GetFileInformationByHandle(file, &info) != FALSE;
        CloseHandle(file);
        Require(found, "read the fixture part's file identity");
        const auto index = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
        log.Line("problem recording 1 777 " + std::to_string(info.dwVolumeSerialNumber) + " " + std::to_string(index) + " " +
                 std::to_string(offset) + " " + std::to_string(length) + " " + part.filename().string());
    };
    const auto report = [&] { return loadertest::ReadFile(PlayerReport(home, home, {}).wstring()); };
    const auto has = [](const std::string& archive, std::string_view text) { return archive.find(text) != archive.npos; };
    const std::string before = R"({"state":"eyes","pairs":101})" "\n";
    const std::string marked = R"({"state":"eyes","pairs":111,"incidents":["problem"],"mark_number":1,"mark_tick":777})" "\n";
    const std::string later = R"({"state":"eyes","pairs":222})" "\n";
    fs::path marked_part;
    {
        Log log;
        Require(log.Open(home.wstring()), "start the first short log");
        PlayerHistory history(home, before.size() + marked.size());
        Require(history.Append(before) && history.Append(marked), "record a mark at a nonzero offset");
        marked_part = history.Current();
        log.Line("recording session " + session(marked_part));
        log.Line("problem marked 1 at tick 777");
        receipt(log, marked_part, before.size(), marked.size());
        Require(history.Append(later) && history.Current() != marked_part, "record again in the next part");
        const auto linked = report();
        Require(has(linked, R"("pairs": 111)") && !has(linked, R"("pairs": 222)") &&
                has(linked, "Recording part containing the last mark"), "select the marked part before the rotation");
        Require(!has(linked, marked_part.filename().string()) && !has(linked, session(marked_part)) &&
                !has(linked, "problem recording") && !has(linked, "mark_number") && !has(linked, "mark_tick"),
                "internal receipt and identity never enter the report");

        const auto held = CreateFileW(marked_part.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        Require(held != INVALID_HANDLE_VALUE, "lock the marked part");
        const auto blocked = report();
        CloseHandle(held);
        Require(has(blocked, R"("pairs": 222)") && !has(blocked, R"("pairs": 111)") &&
                has(blocked, "No verified recording for the last mark"), "a locked part leaves the current recording available");

        auto changed = before + marked;
        const auto witness = changed.find("777");
        Require(witness != changed.npos, "the fixture has the expected mark tick");
        changed[witness] = '8';
        Write(marked_part, changed);
        const auto wrong_row = report();
        Require(has(wrong_row, R"("pairs": 222)") && !has(wrong_row, R"("pairs": 111)"),
                "the same file and offset alone do not verify the line");
        Write(marked_part, before + marked);
        log.Line("problem marked 2 at tick 778");
        const auto no_detail_for_last_mark = report();
        Require(has(no_detail_for_last_mark, R"("pairs": 222)") && !has(no_detail_for_last_mark, R"("pairs": 111)") &&
                has(no_detail_for_last_mark, "No verified recording for the last mark"), "a newer mark without a sample clears the old link");
    }
    {
        Log log;
        Require(log.Open(home.wstring()), "rotate to the second short log");
        PlayerHistory next(home);
        Require(next.Append(R"({"state":"eyes","pairs":333})" "\n"), "record the following session separately");
        const auto older_wall_clock = home / "headset-20010401-000000-0000001-0000000001-000001.jsonl";
        fs::rename(next.Current(), older_wall_clock);
        log.Line("recording session " + session(older_wall_clock));
        const auto current = report();
        Require(has(current, R"("pairs": 333)") && !has(current, R"("pairs": 111)") &&
                !has(current, R"("pairs": 222)") && has(current, "problem marked 2 at tick 778") &&
                !has(current, "Recording part containing the last mark"),
                "the earlier mark stays in history and the current recording survives a backward wall clock");
        log.Line("problem marked 1 at tick 777");
        receipt(log, marked_part, before.size(), marked.size());
        const auto wrong_session = report();
        Require(has(wrong_session, R"("pairs": 333)") && !has(wrong_session, R"("pairs": 111)") &&
                has(wrong_session, "No verified recording for the last mark"), "the same counters cannot attach a part from another session");
    }
    {
        Log log;
        Require(log.Open(home.wstring()), "rotate to a session with recording off");
        log.Line("recording session headset-20010101-000000-0000001-0000000001");
        log.Line("problem marked 1 at tick 901");
        const auto no_current_recording = report();
        Require(!has(no_current_recording, "headset.jsonl") && has(no_current_recording, "problem marked 1 at tick 901"),
                "a mark made with recording off must not attach a previous session");
    }
}

void Measurements() {
    const std::string eyes = R"({"state":"eyes","eye_width":1792,"eye_height":2016})";
    const std::string pair = R"({"pulse":{"viewport":[8,16,2872,1632]}})";
    const auto current = ds2vr::MeasuredStatus(eyes, pair, true);
    for (const std::string kind : {"native", "reduced", "other"}) {
        const auto report = ds2vr::MeasuredStatus(eyes, R"({"pulse":{"viewport":[0,0,2864,1616],"input":")" + kind + R"("}})", true);
        Require(core::JsonString(report, "measure_input") == (kind == "other" ? "" : "VR: stereo input " + kind),
                "only a confirmed stereo source reaches the Player log");
    }
    Require(current.find("measure_input") == current.npos, "viewport dimensions alone cannot prove native input");
    Require(current.find("eye resolution 1792 2016 1432 1616") != current.npos,
            "resolution in the log is per eye, using the actual rect without rounding the configured scale");
    const auto measured = [&](std::string fields, const std::string& viewport = R"({"pulse":{"viewport":[4,8,2148,1216]}})") {
        return ds2vr::MeasuredStatus(eyes.substr(0, eyes.size() - 1) + "," + fields + "}", viewport, true);
    };
    const auto capped = R"("pico_limit_percent":60,"eye_percent":60.0000038)";
    Require(measured(capped).find("eye resolution 1792 2016 1072 1208 PICO 60") != std::string::npos,
            "keep the explicit temporary ceiling with the measured resolution even after float rounding");
    Require(measured(R"("pico_limit_percent":60,"eye_percent":55)", R"({"pulse":{"viewport":[0,0,1968,1112]}})")
                .find("eye resolution 1792 2016 984 1112 PICO 60") != std::string::npos,
            "a lower setting can coexist with the ceiling");
    for (const char* unknown : {R"("eye_percent":60)", R"("pico_limit_percent":0,"eye_percent":60)",
                                R"("pico_limit_percent":60)", R"("pico_limit_percent":true,"eye_percent":60)",
                                R"("pico_limit_percent":60,"eye_percent":80)", R"("pico_limit_percent":60,"eye_percent":49)",
                                R"("pico_limit_percent":60,"eye_percent":55)", R"("pico_limit_percent":61,"eye_percent":60)"}) {
        const auto manual = measured(unknown);
        Require(manual.find("eye resolution 1792 2016 1072 1208") != manual.npos && manual.find("PICO") == manual.npos,
                "neither a low resolution nor a contradictory status proves a PICO limit");
    }
    Require(measured(capped, pair).find("PICO") == std::string::npos &&
            measured(capped, R"({"pulse":{"viewport":[0,0,2144,1616]}})").find("PICO") == std::string::npos,
            "both viewport dimensions must still agree when the status and the view arrive separately");
    for (const char* missing : {"{}", R"({"state":"screen","eye_width":1792,"eye_height":2016})",
                                R"({"state":"eyes","eye_width":0,"eye_height":2016})",
                                R"({"state":"eyes","eye_width":1792.5,"eye_height":2016})"}) {
        Require(ds2vr::MeasuredStatus(missing, pair, false).find("eye resolution") == std::string::npos,
                "flat or invalid samples cannot claim a measured eye resolution");
    }
    for (const char* missing : {"", R"({"pulse":{"viewport":[0,0,2865,1616]}})", R"({"pulse":{"viewport":[8,0,1,100]}})"}) {
        Require(ds2vr::MeasuredStatus(eyes, missing, true).find("eye resolution") == std::string::npos,
                "indivisible or missing stereo samples do not yield a measured eye size");
    }
    const auto drawn = ds2vr::MeasuredStatus(R"({"ok": true})", R"({"pulse":{"viewport":[8,16,2872,1632]}})", true);
    Require(drawn.find(R"("measure_drawn_width": 2864)") != drawn.npos && drawn.find(R"("measure_drawn_height": 1616)") != drawn.npos,
            "actual measured view, both eyes together");
    for (const char* missing : {"", "{}", R"({"pulse":{"viewport":[0,0,120,-1]}})", R"({"pulse":{"viewport":[0,null,12,10]}})"}) {
        const auto absent = ds2vr::MeasuredStatus(R"({"ok":true})", missing, false);
        Require(absent.find("measure_drawn") == absent.npos && absent.find(R"("measure_menu_clear": false)") != absent.npos,
                "missing sample stays unknown");
    }
    const auto card = ds2vr::RecordedCard(R"({"game_memory":{"samples":3,"used_mb":2200,"budget_mb":6300,"outside_mb":24,"pid":9876},"card_busy_percent":80})");
    Require(card.find("2200") != std::string::npos && card.find("6300") != std::string::npos && card.find("9876") == std::string::npos &&
            card.find("total_mb") == std::string::npos, "process memory is labelled, the DXGI budget is not the board's total");
    Require(ds2vr::RecordedCard("{}") == "null", "no card measurement");
    Require(ds2vr::RecordedCard(R"({"game_memory":{"samples":1,"demoted_mb":0}})").find(R"("demoted_mb": 0)") != std::string::npos,
            "zero process demotions can be distinguished from an unavailable reading");
    for (const auto* bad : {"null", "-1", "1e11", R"("private")"}) {
        const std::string status = std::string(R"({"game_memory":{"samples":1,"demoted_mb":)") + bad + "}}";
        Require(ds2vr::RecordedCard(status).find("demoted_mb") == std::string::npos, "omit unknown or invalid demotions");
    }
    const std::string last = R"({"session":{"pid":42,"process":"DS2.exe"},"display_hz":90,"app_fps":30.5,"generating":true,"path":"PrivateName"})";
    const auto rates = ds2vr::RecordedRates(last, 42);
    Require(rates.find("PrivateName") == std::string::npos && rates.find("30.5") != std::string::npos &&
            rates.find("true") != std::string::npos, "only numeric rates and flags of this game");
    Require(ds2vr::RecordedRates(last, 43) == "null" && ds2vr::RecordedRates("{}", 42) == "null", "reject unrelated bridge data");
}

void Volume(const fs::path& root) {
    ds2vr::PlayerHistory recording(root);
    const auto line = std::string(999'997, ' ') + "{}\n";
    for (int i = 0; i < 200; ++i) Require(recording.Append(line), "record 1 MB");
    const auto full = recording.Current();
    Require(fs::file_size(full) == 200'000'000 && recording.Append("{}\n") && recording.Current() != full &&
            fs::file_size(full) == 200'000'000 && fs::file_size(recording.Current()) == 3, "real 200 MB rollover, old part untouched");
}

void Interrupted(const fs::path& root) {
    const auto path = root / "incomplete.zip";
    bool failed = false;
    try {
        ds2vr::ReportZip zip(path);
        zip.Begin("../private");
    } catch (const std::runtime_error&) { failed = true; }
    Require(failed && !fs::exists(path) && !fs::exists(root / "incomplete.zip.partial"), "no half archive on bad name");
    Write(path, "keep this");
    failed = false;
    try {
        ds2vr::ReportZip zip(path);
        zip.Add("relatorio.txt", "new");
        zip.Finish();
    } catch (const std::runtime_error&) { failed = true; }
    Require(failed && loadertest::ReadFile(path.wstring()) == "keep this" && !fs::exists(root / "incomplete.zip.partial"),
            "an earlier archive is never overwritten");
}

void Export(const fs::path& root) {
    const auto home = root / "home";
    Require(fs::create_directory(home), "fresh session");
    Rotate(home);
    Write(home / "headset.jsonl",
          R"({"at":1798323456.125,"state":"eyes","pairs":121,"eye_width":2016,"spray_at":null,"spray_read":4,"spray_worst":42,)"
          R"("arms_log":{"poses":[[1,-2,3,"PrivateName",76561198234567890]],"name":"PrivateName"},"incidents":["PrivateName"],)"
          R"("user":"PrivateName","save":"76561198234567890","path":"C:\\Users\\PrivateName\\Steam","hands":[4,5]})" "\n"
          "unreadable sample\n"
          R"({"at":1798323458.25,"state":"PrivateName","pairs":"PrivateName","spray_at":1,"spray_worst":45,"on":true})" "\n"
          R"({"at":3,"pairs":999})");  // no final newline while a writer still owns the line
    Write(home / "76561198234567890.sav", "SecretSave");
    Write(home / "capture.png", "SecretPicture");
    Write(home / "fit.json", "PrivateName");
    const auto faults = home / "faults";
    fs::create_directory(faults);
    const auto latest = faults / "fault-134000000000000011-12.txt";
    const auto dump = faults / "fault-134000000000000011-12.dmp";
    Write(faults / "fault-134000000000000010-12.txt", "thread 12 exception 0x22222222\n");
    Minidump(faults / "fault-134000000000000010-12.dmp", 12, 0x22222222);
    Write(latest,
          "thread 12 exception 0xc0000005\n 1 version.dll+0x1ab C:\\Users\\PrivateName\n 2 DS2.exe+0x987\n");
    Write(faults / "fault-xyz.txt", "PrivateName");
    Write(faults / "fault-999.txt", "thread 15 exception 0x33333333\n");
    Write(faults / "fault-134000000000000012-12.txt", "unrelated text\n");
    Require(ds2vr::LastPlayerFault(home) == latest, "unrelated files cannot hide a genuine fault without a dump");
    const auto onlySummary = [&] {
        const auto file = ds2vr::PlayerReport(home, home, {"", false, true});
        const auto zip = loadertest::ReadFile(file.wstring());
        return zip.find("exception 0xc0000005") != zip.npos && zip.find("context-x64.bin") == zip.npos;
    };
    Require(onlySummary(), "a missing dump keeps the latest fault text without borrowing an older context");
    Minidump(dump, 15);
    Require(onlySummary(), "a different thread's registers stay private");
    Minidump(dump, 12, 0x80000003);
    Require(onlySummary(), "a different exception's registers stay private");
    Minidump(dump, 12);
    const std::string description = "Tracking on the right\nC:\\Users\\PrivateName\\home\nSTEAM_1:1:1234\n76561198234567890\n"
                                    "PeRsOnA= SyntheticPersona\nLogin:\r\n  SplitLogin\r\nobs_password=SampleCredential\n"
                                    "\"AccountName\":\n  \"SplitAccount\",\"PersonaName\":\r\n  \"SplitPersona\"\n"
                                    "{\"Steam\":\"first\",\"Login\":\n\"SplitSecond\"}\nTracking recovered";
    for (int mask = 0; mask < 4; ++mask) {
        const auto folder = root / std::to_string(mask);
        fs::create_directory(folder);
        const auto file = ds2vr::PlayerReport(home, folder, {description, (mask & 1) != 0, (mask & 2) != 0});
        Require(file.parent_path() == folder && file.extension() == ".zip", "one report per consent combination");
        const auto zip = loadertest::ReadFile(file.wstring());
        Require(zip.find("SyntheticPersona") == zip.npos && zip.find("marks removed text") != zip.npos,
                "the archive omits a labelled alias and indicates redaction");
        Require(zip.find("SampleCredential") == zip.npos && zip.find("Tracking recovered") != zip.npos,
                "the ZIP keeps the diagnostic after a pasted password for every consent combination");
    }
    const auto omitted = ds2vr::PlayerReport(home, home, {"\xff", false, false});
    Require(loadertest::ReadFile(omitted.wstring()).find("Description omitted for privacy") != std::string::npos,
            "the archive acknowledges a description the filter could not process");
    Write(dump, "PrivateName");
    Require(onlySummary(), "damaged dump omitted");
}

}  // namespace

int wmain(int argc, wchar_t** argv) try {
    Require(argc == 2 || (argc == 3 && std::wstring_view(argv[2]) == L"--volume"), "scratch folder");
    const fs::path root(argv[1]);
    Require(root.is_absolute() && fs::is_empty(root), "isolated test directory");
    if (argc == 3) { Volume(root); return 0; }
    Measurements();
    Filter();
    BlockedRotation(root);
    RecordingMenu(root);
    RecoverPreference(root);
    History(root);
    InterruptedReceipt(root);
    MarkedRecording(root);
    Interrupted(root);
    PrivateDataGuard(root);
    Retention(root);
    Export(root);
    return 0;
} catch (const std::exception& e) {
    loadertest::Fail(e.what());
}
