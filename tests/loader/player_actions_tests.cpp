// The same launcher actions, resources, package payload and file operations with no real game, Steam or user folders.
#include "app.h"
#include "page_window.h"

#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <vector>

#include "common.h"
#include "core/dlssg_card.h"
#include "core/json.h"
#include "core/json_read.h"
#include "loader/log.h"
#include "loader/player_history.h"
#include "loader/player_measure.h"

namespace fs = std::filesystem;
using loadertest::Require;
using player::Read;
using player::Save;

namespace {
fs::path desktop, documents, chosen, steam_game, opened, observed_image;
std::vector<fs::path> layers;
bool ready = true, fresh = false;
bool simulator = false;
unsigned launches = 0, steam_reads = 0;
}  // namespace

namespace player {
fs::path Desktop() { return desktop; }
fs::path Documents() { return documents; }
fs::path ChooseFolder() { return chosen; }
std::vector<fs::path> ImplicitLayers() { return layers; }
SteamInstall SteamGame() {
    ++steam_reads;
    return {steam_game, fresh};
}
void StartSteam(const fs::path& game) {
    Require(SameFolder(game, steam_game), "launch was bound to the registered Steam game");
    opened = game;
    ++launches;
}
void StartSteam(const fs::path& game, bool require_fresh) {
    if (require_fresh && !SteamGame().fresh) throw std::runtime_error("changed");
    StartSteam(game);
}
bool Runtime() { return ready; }
bool Simulator() { return simulator; }
fs::path RunningImage(std::string& started) { started = "[2026-12-29 10:00:00.000] "; return observed_image; }
std::string Dlss(const fs::path&) { return "1.2.3"; }
}  // namespace player

namespace {

const core::JsonValue& Field(const core::JsonValue& result, std::string_view key) {
    const auto* value = result.Find(key);
    Require(value != nullptr, "missing field " + std::string(key));
    return *value;
}

core::JsonValue Ask(player::App& app, std::string_view text, std::string_view expected = {}) {
    std::string error;
    const auto reply = app.Action(text);
    auto result = core::ReadJson(reply, error);
    Require(result && result->IsObject(), "launcher JSON: " + error);
    const auto& ok = Field(*result, "ok");
    Require(ok.IsBool() && ok.yes == expected.empty(), "unexpected launcher reply for " + std::string(text) + ": " + reply.substr(0, 150));
    if (!expected.empty()) Require(Field(*result, "error").text == expected, "unexpected error " + reply);
    return *result;
}

constexpr auto kState = R"({"action":"state"})";
constexpr auto kInstall = R"({"action":"install","game_revision":"0"})";
constexpr auto kRemove = R"({"action":"remove","game_revision":"0","confirm":true})";
constexpr auto kPlay = R"({"action":"play","game_revision":"0"})";
constexpr auto kManual = "12345678901234567/manualsave1.dat";
constexpr auto kCheckpoint = "12345678901234568/checkpointsave2.dat";

static_assert(core::DlssgCardName(L"NVIDIA GeForce RTX 4080"));
static_assert(core::DlssgCardName(L"GeForce RTX 5070 Laptop GPU"));
static_assert(!core::DlssgCardName(L"NVIDIA GeForce RTX 3080"));
static_assert(!core::DlssgCardName(L"NVIDIA RTX 4000"));
static_assert(!core::DlssgCardName(L"NVIDIA GeForce RTX 40801"));
static_assert(!core::DlssgCardName(L"GeForce RTX 4"));

void Radeon(const player::Files& files) {
    player::App app(files, {"Radeon", 16384, false, true});
    auto fit = core::Fit{};
    auto& options = fit.Player();
    options.picture = 2;
    fit.Set(core::FitKey::OwnRenderScale, 95);
    const auto path = files.home / "fit.json";
    Save(path, fit.Json());
    const auto state = Ask(app, kState);
    Require(Field(state, "amd").yes && Field(state, "dlss").text.empty(), "no DLSS report for an AMD card");
    Ask(app, R"({"action":"measure","game_revision":"0"})", "choice");
    Ask(app, R"({"action":"ofxr"})", "choice");
    const auto request = R"({"action":"save","pt":true,"quality":1,"picture":0,"triple":false,"own_scale":80,"other_scale":85,"revision":")" +
                         Field(state, "revision").text;
    Ask(app, request + R"(","frames":2})", "choice");
    Ask(app, request + R"(","frames":0})");
    const auto edited = core::Fit::FromJson(Read(path));
    Require(edited && edited->Get(core::FitKey::OwnRenderScale) == 95 && Field(Ask(app, kState), "picture").number == 2 &&
            Field(Ask(app, kState), "quality").number == 1, "a fixed FSR profile leaves other cards' preferences intact");
    fs::remove(path);
}

void Profile(player::App& app, const fs::path& home) {
    const auto file = home / "fit.json";
    const auto initial = Ask(app, kState);
    Require(Field(initial, "revision").text == "absent" && Field(initial, "quality").number == 2 &&
            Field(initial, "frames").number == 0 && Field(initial, "picture").number == 0, "default picture and automatic frames");
    const auto settings = [](std::string revision, int scale, int frames = 0, int other = 100, int hz = -1) {
        return R"({"action":"save","pt":true,"quality":3,"picture":2,"triple":true,"punch_on_b":0,"revision":")" +
            revision + R"(","own_scale":)" + std::to_string(scale) + R"(,"other_scale":)" + std::to_string(other) +
            (hz < 0 ? std::string{} : R"(,"preferred_hz":)" + std::to_string(hz)) +
            R"(,"frames":)" + std::to_string(frames) + "}";
    };
    Require(Field(initial, "preferred_hz").number == 0, "no headset rate is assumed at first launch");
    Ask(app, settings("absent", 100, 0, 100, 73), "choice");
    Ask(app, settings("absent", 45), "choice");
    Ask(app, settings("absent", 100, 1, 45), "choice");
    Ask(app, settings("absent", 81), "choice");
    Ask(app, settings("absent", 100, 1, 79), "choice");
    for (const int legacy : {2, 3}) Ask(app, settings("absent", 100, legacy), "choice");
    Require(!fs::exists(file), "invalid choices wrote no profile");
    const auto saved = Ask(app, settings("absent", 95, 0, 100, 72));
    Require(Field(saved, "preferred_hz").number == 72 && Field(saved, "hz").number == Field(initial, "hz").number,
            "requested frequency must not replace a measured value");
    Require(Field(saved, "picture").number == 2 && Field(saved, "quality").number == 3 && Field(saved, "triple").yes &&
            Field(saved, "own_scale").number == 95 && Field(saved, "other_scale").number == 100 &&
            Field(saved, "revision").text == player::Revision(file), "saved options");
    const auto switched = Ask(app, settings(player::Revision(file), 95, 1));
    Require(Field(switched, "frames").number == 1 && Field(switched, "preferred_hz").number == 72 &&
            Field(switched, "own_scale").number == 95 && Field(switched, "other_scale").number == 100, "switching generators preserves separate render scales");
    Ask(app, settings("absent", 85), "changedfit");
    auto fit = core::Fit::FromJson(Read(file));
    Require(fit && fit->language() == core::UiLanguage::Portuguese, "Portuguese saved in the game profile");
    fit->Player().guided = true;
    fit->Player().wheel_tutorial = 1;
    fit->Set(core::FitKey::TipsWhen, 2);
    Save(file, fit->Json());
    const auto after_game = Read(file);
    Ask(app, settings(Field(saved, "revision").text, 90), "changedfit");
    Require(Read(file) == after_game, "a stale PC tab cannot discard work in the headset");
    Ask(app, settings(player::Revision(file), 90));
    fit = core::Fit::FromJson(Read(file));
    Require(fit && fit->Player().frames == 0 && fit->Player().guided && fit->WheelTutorial() == 1 && fit->Get(core::FitKey::TipsWhen) == 2,
            "return to native frames while preserving first steps, wheel progress and unedited settings");
    const auto before_damage = Read(file);
    Save(file, "{");
    Require(Field(Ask(app, kState), "revision").text.empty(), "profile read failure shown");
    Ask(app, settings("", 90), "profile");
    Require(Read(file) == "{", "did not overwrite an unreadable profile");
    Save(file, before_damage);
    Ask(app, R"({"action":"record","on":true})");
    Require(Read(home / "record-next") == "1", "request next recording");
    const auto current_session = ds2vr::RecordMode(home, true);
    const auto following_launch = Ask(app, R"({"action":"busy"})");
    Require(current_session == 1 && !Field(following_launch, "record").yes &&
            !Field(following_launch, "always").yes && !Field(following_launch, "record_unavailable").yes &&
            !Field(Ask(app, kState), "record").yes && !fs::exists(home / "record-next"),
            "the next-launch preference turns off when the game claims one session, even while it records");
    Ask(app, R"({"action":"record","on":true})");
    Ask(app, R"({"action":"record","on":false})");
    Require(!fs::exists(home / "record-next"), "cancel recording");
    const auto always = Ask(app, R"({"action":"record","on":true,"always":true})");
    Require(Read(home / "record-next") == "2" && Field(always, "always").yes, "record across game sessions");
    const auto locked = CreateFileW((home / "record-next").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(locked != INVALID_HANDLE_VALUE, "lock recording marker");
    const auto unavailable = Ask(app, kState);
    CloseHandle(locked);
    Require(Field(unavailable, "record_unavailable").yes && !Field(always, "record_unavailable").yes &&
            Field(Ask(app, kState), "always").yes, "a locked recording marker cannot be mistaken for recording off");
    Ask(app, R"({"action":"record","on":false,"always":false})");
    Require(!fs::exists(home / "record-next"), "stop recording across sessions");
}

void Page(player::App& app) {
    Require(FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14)) != nullptr, "player application icon");
    const auto html = player::Page("sample-key");
    for (const char* needle : {"DS2 VR Player", "Every session", "Todas as sessões", "sample-key", "How to play", "Como jogar", "Instalar", "Remover", "90 Hz", "72 Hz",
                               "Common questions", "Dúvidas comuns", "Compatibility", "Compatibilidade", "Wait for Steam to sync", "Aguarde a sincronização do Steam"})
        Require(html.find(needle) != html.npos, std::string("missing from page: ") + needle);
    for (const char* needle : {"{{TOKEN}}", "{{LANGUAGE}}", "/*LOOK*/", "/*FONTS*/", "vrdev.py", "obs-start", "data-view=\"trials\""})
        Require(html.find(needle) == html.npos, std::string("unexpected page content: ") + needle);
    for (int id : {107, 108, 109}) Require(player::Asset(id).size() > 1000, "packaged fonts");
    auto controls = Ask(app, R"({"action":"controls"})");
    Require(!Field(controls, "controls").items.empty(), "bilingual controls");
    Ask(app, R"({"action":"test"})", "choice");
    Ask(app, "{", "choice");
}

void Reports(player::App& app, const player::Files& files) {
    const auto& home = files.home;
    const auto receipt = home / "fault-seen.txt";
    constexpr auto first = "fault-134000000000000010-10.txt";
    constexpr auto second = "fault-134000000000000011-10.txt";
    constexpr auto third = "fault-134000000000000012-10.txt";
    const auto ack = [](const std::string& id) { return R"({"action":"ack","fault_id":")" + id + R"("})"; };
    Require(!Field(Ask(app, kState), "fault").yes, "no fault on a clean install");
    player::Create(home / "faults");
    Save(home / "faults" / first, "thread 10 exception 0xc0000005\n");
    const auto first_notice = Ask(app, kState);
    const auto first_id = Field(first_notice, "fault_id").text;
    Require(Field(first_notice, "fault").yes && !first_id.empty() && first_id != first, "opaque notice for a recorded fault");
    Save(home / "faults" / second, "thread 10 exception 0xc0000005\n");
    const auto second_notice = Ask(app, ack(first_id));
    const auto second_id = Field(second_notice, "fault_id").text;
    Require(Field(second_notice, "fault").yes && second_id != first_id && Read(receipt) == first,
            "confirm the fault shown at click time and continue to show a new fault");
    Require(Field(Ask(app, ack(first_id)), "fault").yes && Read(receipt) == first, "ignore a stale notice");

    player::App other(files, {});
    Save(home / "faults" / third, "thread 10 exception 0xc0000005\n");
    const auto other_notice = Ask(other, kState);
    Require(!Field(Ask(other, ack(Field(other_notice, "fault_id").text)), "fault").yes && Read(receipt) == third,
            "acknowledge the newer notice in another launcher");
    Require(!Field(Ask(app, ack(second_id)), "fault").yes && Read(receipt) == third,
            "an older notice must not replace another launcher's receipt");

    Save(receipt, "unrecognized old receipt");
    player::App unreadable(files, {});
    const auto notice = Ask(unreadable, kState);
    Require(Field(notice, "fault").yes, "a malformed receipt must not hide faults or stop the launcher");
    Ask(unreadable, ack(Field(notice, "fault_id").text), "write");
    Require(Read(receipt) == "unrecognized old receipt", "invalid receipt is not overwritten");
    Save(receipt, third);
    const auto destination = desktop;
    const auto request = R"({"action":"report","description":"fixture","hands":true,"memory":true})";
    // All the test paths are local. Exercise rejection before ZIP creation without contacting any remote folder.
    desktop = destination / ".." / destination.filename();
    Ask(app, request, "report-folder");
    desktop = files.game;
    Ask(app, request, "report-folder");
    desktop = destination;
    auto uncertain = files;
    uncertain.home = home / ".." / home.filename();
    player::App indirect(uncertain, {});
    Ask(indirect, request, "report-folder");
    auto overlap = files;
    overlap.saves = destination.parent_path();
    player::App in_saves(overlap, {});
    Ask(in_saves, request, "report-folder");
    Require(fs::is_empty(desktop) && std::distance(fs::directory_iterator(files.game), fs::directory_iterator{}) == 2,
            "refused report folders contain neither exports nor partial ZIPs");
    const auto file = Ask(app, R"({"action":"report","description":"lost tracking"})");
    const auto report = desktop / Field(file, "file").text;
    Require(report.parent_path() == desktop && report.extension() == ".zip" && Read(report).starts_with("PK"), "local desktop zip");
}

std::size_t Backups(const fs::path& home) {
    std::size_t count = 0;
    for (const auto& item : fs::directory_iterator(home / "backups")) {
        Require(item.path().extension() != ".partial" && Read(item.path() / kManual) == "one" &&
                Read(item.path() / kCheckpoint) == "two", "each backup contains both profiles");
        ++count;
    }
    return count;
}

void History(player::App& app, const fs::path& home) {
    constexpr std::string_view stamp = "[2026-12-27 00:02:03.004] ";
    const auto log = [&](const char* file, std::initializer_list<std::string_view> lines) {
        std::string text;
        for (const auto line : lines) {
            text += stamp;
            text += line;
            text += '\n';
        }
        Save(home / file, text);
    };
    log("ds2vr.1.log", {"display Hz 90", "tracked controllers 2", "eye resolution 1280 1440 1024 1152"});
    log("ds2vr.log", {"VR is waiting"});
    const auto latest = Ask(app, kState);
    Require(Field(latest, "session_recorded").yes && Field(latest, "hz").number == 0 && Field(latest, "controllers").number == -1 &&
            Field(latest, "control_inputs").number == -1 && Field(latest, "eye_width").number == 0 && Field(latest, "drawn_height").number == 0,
            "a newer session with no measured rate never inherits an older rate or controllers");
    log("ds2vr.log", {"display Hz 80", "display Hz 90other", "tracked controllers 1", "tracked controllers 3",
        "VR: controller inputs 8190", "VR: controller inputs 65536", "VR: controller inputs 5bad", "eye resolution 1280 1440 1024 1152",
        "eye resolution 1792 2016 1434 1613", "eye resolution 1 2 3 4bad", "eye resolution 1 2 3", "eye resolution 1 -2 3 4", "eye resolution 1 2 3 0"});
    const auto measured = Ask(app, kState);
    Require(Field(measured, "hz").number == 80 && Field(measured, "controllers").number == 1 && Field(measured, "control_inputs").number == 8190,
            "latest recorded headset data excludes an unavailable Menu");
    Require(Field(measured, "eye_width").number == 1792 && Field(measured, "eye_height").number == 2016 &&
            Field(measured, "drawn_width").number == 1434 && Field(measured, "drawn_height").number == 1613,
            "the latest complete measurement keeps per-eye output and actual drawing size separate");
}

void PlayerWindow() {
    const std::wstring token(48, L'a');
    const auto url = L"http://127.0.0.1:51732/" + token + L"/";
    const fs::path x86 = LR"(C:\Program Files (x86))", x64 = LR"(C:\Program Files)";
    const fs::path relative = LR"(Microsoft\Edge\Application\msedge.exe)";
    std::vector<fs::path> checked, started;
    std::vector<std::wstring> commands, defaults;
    fs::path present = x86 / relative;
    bool launched = true, opened_default = true;
    const auto roots = [&](bool first) { return first ? x86 : x64; };
    const auto installed = [&](const fs::path& exe) {
        checked.push_back(exe);
        return exe == present;
    };
    const auto start = [&](const fs::path& exe, const std::wstring& command) {
        started.push_back(exe);
        commands.push_back(command);
        return launched;
    };
    const auto fallback = [&](const std::wstring& page) {
        defaults.push_back(page);
        return opened_default;
    };
    const auto show = [&](const std::wstring& page, long width, long height) {
        checked.clear();
        started.clear();
        commands.clear();
        defaults.clear();
        return player::ShowPlayerPage(page, width, height, roots, installed, start, fallback);
    };
    Require(show(url, 1920, 1040) && checked.size() == 1 && started == checked && defaults.empty() &&
            commands.front() == L"\"" + present.native() + L"\" --app=" + url + L" --window-size=1200,880",
            "use the installed x86 instance and pass one exact local address");
    present = x64 / relative;
    Require(show(url, 960, 540) && checked.size() == 2 && started == std::vector<fs::path>{present} && defaults.empty() &&
            commands.front() == L"\"" + present.native() + L"\" --app=" + url + L" --window-size=960,540",
            "the second location works on a smaller desktop");
    Require(show(url, 0, 0) && commands.size() == 1 && commands.front().ends_with(L" --app=" + url),
            "let the browser choose a size if the monitor is unknown");
    launched = false;
    Require(show(url, 1280, 720) && started.size() == 1 && defaults == std::vector<std::wstring>{url},
            "a refused process launch falls back once to the same address");
    present.clear();
    Require(show(url, 1280, 720) && started.empty() && defaults == std::vector<std::wstring>{url},
            "no installed Edge needs only the default browser");
    opened_default = false;
    Require(!show(url, 0, 0) && defaults.size() == 1, "a failed default browser is reported to the player");
    for (const auto& invalid : {L"https://example.invalid/" + token + L"/", L"http://127.0.0.1:0/" + token + L"/",
                                L"http://127.0.0.1:65536/" + token + L"/", url + L" --extra", url + L"\"",
                                url.substr(0, url.size() - 2) + L"/", url + L"?query", url + L'\0'}) {
        Require(!show(invalid, 800, 600) && checked.empty() && started.empty() && defaults.empty(),
                "reject foreign or malformed addresses before looking up applications");
    }
    const auto unsafe = [](bool first) { return fs::path(first ? LR"(\\server\folder)" : L"relative"); };
    Require(!player::ShowPlayerPage(url, 800, 600, unsafe, installed, start, fallback) && checked.empty() &&
            started.empty() && defaults == std::vector<std::wstring>{url}, "do not look for Edge on a remote or relative path");
}

void StartupModes() {
    using player::StartFor;
    using player::Startup;
    Require(StartFor(L"") == Startup::Window && StartFor(L"--verify-package") == Startup::Verify, "launcher startup");
    Require(StartFor(L"\"--verify-package\" ") == Startup::Verify && StartFor(L"--verify-package\t") == Startup::Verify,
            "quoted package checks stay offline");
    Require(StartFor(L"--verify-package extra") == Startup::Invalid && StartFor(L"--wrong") == Startup::Invalid,
            "a malformed package check must not open the launcher");
}

void SteamRegistration(const fs::path& root) {
    const auto steam = root / "Steam";
    const auto library = root / "Second Steam library";
    const auto game = library / "steamapps/common/Example Game";
    fs::create_directories(steam / "steamapps");
    fs::create_directories(game);
    Save(game / "stand-in.exe", "abc");
    const auto library_vdf = [&](std::string_view claimed) {
        Save(steam / "steamapps/libraryfolders.vdf", "\"libraryfolders\" {\"7\" {\"path\" \"" + ds2vr::Utf8(library.generic_wstring()) +
             "\" \"apps\" {" + std::string(claimed) + "}}}");
    };
    const auto manifest = [&](std::string_view app, std::optional<std::string_view> last_played) {
        const auto played = last_played ? " \"LastPlayed\" \"" + std::string(*last_played) + "\"" : "";
        Save(library / "steamapps/appmanifest_99.acf", "\"AppState\" {\"appid\" \"" + std::string(app) +
             "\" \"installdir\" \"Example Game\"" + played + "}");
    };
    library_vdf("\"99\" \"1\"");
    manifest("99", "0");
    const auto found = player::FindSteamInstall(steam, "99", L"stand-in.exe");
    Require(player::SameFolder(found.game, game) && found.fresh, "the registered app in a different library with no game data");
    const auto home = root / "Steam fixture home", saves = root / "Missing fixture saves";
    documents = saves;
    fs::create_directory(home);
    const auto digest = player::Revision(game / "stand-in.exe");
    const ds2vr::Build builds[] = {{"1.0", 3, digest}};
    const player::Files files{game, saves, home, L"stand-in.exe", L"version.dll", "fixture", builds, [] { return false; }};
    player::App app(files, {});
    steam_game = found.game;
    fresh = found.fresh;
    Require(Field(Ask(app, kState), "empty_saves").yes && !Field(Ask(app, kInstall), "backed_up").yes,
            "an explicit zero allows a new installation without inventing a save backup");
    Ask(app, kRemove);
    const std::optional<std::string_view> uncertain_played[] = {std::nullopt, "", "invalid", "0x0"};
    for (const auto played : uncertain_played) {
        manifest("99", played);
        const auto uncertain = player::FindSteamInstall(steam, "99", L"stand-in.exe");
        Require(player::SameFolder(uncertain.game, game) && !uncertain.fresh, "no explicit zero means unknown play history");
        steam_game = uncertain.game;
        fresh = uncertain.fresh;
        Require(Field(Ask(app, kState), "unverified_saves").yes, "launcher identifies the absence of verified saves");
        Ask(app, kInstall, "saves-unverified");
        Ask(app, R"({"action":"play","game_revision":"0","expected_record":0})", "saves-unverified");
        Require(!fs::exists(game / "version.dll") && !fs::exists(home / "backups") && !fs::exists(saves) && !launches,
                "an uncertain first launch cannot install, launch or claim a backup");
    }
    manifest("99", "100");
    Require(!player::FindSteamInstall(steam, "99", L"stand-in.exe").fresh, "previous Steam play makes missing saves uncertain");
    manifest("98", "0");
    Require(player::FindSteamInstall(steam, "99", L"stand-in.exe").game.empty(), "the filename alone does not establish the app identity");
    manifest("99", "0");
    fs::create_directories(steam / "userdata/1/99");
    Save(steam / "userdata/1/99/remotecache.vdf", "local Cloud index");
    Require(!player::FindSteamInstall(steam, "99", L"stand-in.exe").fresh, "local Steam data makes missing saves uncertain");
    library_vdf("");
    fs::create_directories(steam / "steamapps/common/Example Game");
    Save(steam / "steamapps/common/Example Game/stand-in.exe", "other");
    Save(steam / "steamapps/appmanifest_99.acf", Read(library / "steamapps/appmanifest_99.acf"));
    Require(player::FindSteamInstall(steam, "99", L"stand-in.exe").game.empty(), "ambiguous manifests cannot choose an installation");
}

// A fully extracted package can be rehearsed from its directory without starting Steam or loading package code.
void CheckPackage() {
    const auto exe = fs::current_path() / L"DS2 VR Player.exe";
    const auto handle = LoadLibraryExW(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    Require(handle != nullptr, "open the packaged launcher as data");
    for (int id = 101; id <= 110; ++id) {
        const auto res = FindResourceW(handle, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
        Require(res != nullptr, "packaged resource");
        const auto size = SizeofResource(handle, res);
        const auto data = static_cast<const char*>(LockResource(LoadResource(handle, res)));
        Require(data && std::string_view(data, size) == player::Asset(id), "all tested resources match the extracted launcher");
    }
    FreeLibrary(handle);
    const auto dll = player::Asset(101);
    Require(Read(fs::current_path() / L"Manual/version.dll", dll.size()) == dll, "manual and launcher installs use the same bytes");
}

bool StopRequested() {
    DWORD available = 0;
    return !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &available, nullptr) || available > 0;
}

#include "player_backups.inl"
#include "player_calibration.inl"
#include "player_ultra.inl"

void ExternalProfiles(player::Files files) {
    const auto before = launches;
    const auto root = files.home.parent_path();
    files.home = root / "Private profiles";
    player::Create(files.home);
    const auto store = files.home / "bridge";
    player::Create(store);
    Save(store / "selected", "legacy");
    const auto fit = files.home / "fit.json";
    const auto tray = root / "ofxr-bridge";
    const auto profile = tray / "Profiles" / (files.executable + L".ini");
    const auto manifest = tray / "XR_APILAYER_OFXRBridge_manual-1-2.json";
    fs::create_directories(profile.parent_path());
    const auto source = "[ofxr]\nenabled=1\n[overlay]\nenabled=0\n";
    Save(profile, source);
    player::App app(files, {"NVIDIA GeForce RTX 4080", 16384, true, false});
    for (const auto mode : {2, 3}) {
        const auto previous = R"({"version":4,"player_picture":2,"player_quality":1,"triple_72":1,"first_steps":1,)"
            R"("ui_language":1,"camera_height_cm":7,"smooth_turn_dps":120,"own_render_scale_percent":90,)"
            R"("render_scale_percent":95,"player_frames":)" + std::to_string(mode) + "}";
        Save(fit, previous);
        const auto state = Ask(app, kState);
        Require(Field(state, "frames").number == 1 && Field(state, "legacy_ofxr").yes &&
                Field(state, "other_scale").number == 95 && Field(state, "own_scale").number == 90 &&
                !state.Find("hybrid") && !state.Find("dlssg") && Read(fit) == previous,
                "both old routes preview stereo without changing the file or switching on native frames");
        Ask(app, R"({"action":"migrate","revision":"absent"})", "changedfit");
        Require(Read(fit) == previous, "stale migration cannot overwrite the profile");
        const auto migrated = Ask(app, R"({"action":"migrate","revision":")" + Field(state, "revision").text + R"("})");
        const auto after = core::Fit::FromJson(Read(fit));
        player::App reopened(files, {});
        Require(after && !Field(migrated, "legacy_ofxr").yes && !Field(Ask(reopened, kState), "legacy_ofxr").yes &&
                Field(migrated, "frames").number == 1 && Field(migrated, "picture").number == 2 &&
                Field(migrated, "own_scale").number == 90 && Field(migrated, "other_scale").number == 95 &&
                Field(migrated, "quality").number == 1 && Field(migrated, "triple").yes &&
                after->language() == core::UiLanguage::Portuguese && after->Get(core::FitKey::SmoothTurn) == 120 &&
                after->Get(core::FitKey::CameraHeight) == 7 && Field(migrated, "language").text == "pt-BR",
                "one confirmation keeps both scales, the previous native profile, language and personal fit");
    }
    Ask(app, R"({"action":"ofxr"})", "choice");
    Require(Field(Ask(app, kState), "external_ofxr").text == "off", "a saved profile alone is not a registered layer");
    layers = {manifest};
    Save(manifest, R"({"api_layer":{"name":"XR_APILAYER_OFXRBridge","library_path":"XR_APILAYER_XRFrameBridge_diagnostic.dll"}})");
    Require(Field(Ask(app, kState), "external_ofxr").text == "off", "a stale registration has no working library");
    Save(tray / "XR_APILAYER_XRFrameBridge_diagnostic.dll", files.payload);
    player::App amd(files, {"Radeon", 16384, false, true});
    for (auto* card : {&app, &amd}) {
        const auto stereo = Ask(*card, kState);
        Require(!Field(stereo, "frame_conflict").yes && !Field(stereo, "frame_warning").yes &&
                Field(stereo, "external_ofxr").text == "enabled",
                "GeForce and Radeon can use external OFXR without native generation");
    }
    Save(fit, R"({"version":4,"player_frames":0})");
    for (auto* card : {&app, &amd}) {
        const auto native = Ask(*card, kState);
        Require(Field(native, "frame_conflict").yes && !Field(native, "legacy_ofxr").yes,
                "show the conflict for native generation and a registered enabled profile");
        Ask(*card, kPlay, "external-frames");
    }
    Require(Read(profile) == source && Read(store / "selected") == "legacy" && launches == before,
            "double generation cannot launch Steam or change external or legacy files");
    Save(profile, "[ofxr]\nenabled=0\n");
    for (auto* card : {&app, &amd}) {
        const auto disabled = Ask(*card, kState);
        Require(!Field(disabled, "frame_conflict").yes && Field(disabled, "frame_warning").yes &&
                Field(disabled, "external_ofxr").text == "disabled", "a disabled profile can still load an implicit layer");
    }
    Save(profile, "[ofxr]\nenabled=1\nenabled=0\n");
    const auto unclear = Ask(app, kState);
    Require(Field(unclear, "external_ofxr").text == "registered" && Field(unclear, "frame_warning").yes &&
            !Field(unclear, "frame_conflict").yes, "ambiguous settings prompt caution without claiming generation");
    Save(fit, R"({"version":4,"player_frames":1})");
    Require(!Field(Ask(amd, kState), "frame_warning").yes && !Field(Ask(app, kState), "frame_warning").yes,
            "neither card needs a warning without native generation");
    Require(Read(profile) == "[ofxr]\nenabled=1\nenabled=0\n" && launches == before, "no external profile edits or game launches");
    Save(profile, source);
    const auto saved = Read(fit);
    for (auto* card : {&app, &amd}) {
        const auto calls = launches;
        const auto reply = Ask(*card, kPlay);
        Require(Field(reply, "opening").yes && Field(reply, "backed_up").yes && launches == calls + 1 &&
                Field(reply, "external_ofxr").text == "enabled" && Read(profile) == source && Read(fit) == saved,
                "native stereo with OFXR backs up progress and reaches Steam without rewriting either profile");
        player::ForgetLaunch(files.home);
    }
    layers.clear();
}

void Comfort(player::Files files) {
    files.home = files.home.parent_path() / "Comfort";
    player::Create(files.home);
    const auto path = files.home / "fit.json";
    auto fit = core::Fit{};
    fit.SetLanguage(core::UiLanguage::Portuguese);
    fit.Player().picture = 2;
    fit.Player().guided = true;
    using Key = core::FitKey;
    fit.Set(Key::OwnRenderScale, 95);
    fit.Set(Key::RenderScale, 85);
    fit.Set(Key::CameraHeight, 12);
    fit.Set(Key::SmoothTurn, 105);
    fit.Set(Key::PunchOnB, 1);
    fit.Set(Key::AutoReload, 1);
    fit.Set(Key::WristAlways, 0);
    fit.Set(Key::WatchBuzz, 0);
    fit.Set(Key::TipsWhen, 2);
    Save(path, fit.Json());
    player::App app(files, {"NVIDIA GeForce test fixture", 16000, true, false});
    const auto before = Ask(app, kState);
    const auto& presets = Field(before, "presets");
    Require(Field(Field(presets, "immersive"), "magazine_on_b").number == 1 &&
            Field(Field(presets, "comfort"), "scene_way").number == 1 &&
            !Field(presets, "comfort").Find("punch_on_b") && Read(path) == fit.Json(),
            "opening either preview must leave a personal fit untouched");
    const auto command = [](std::string preset, std::string keys, std::string revision) {
        return R"({"action":"preset","preset":")" + preset + R"(","keys":)" + keys + R"(,"revision":")" + revision + R"("})";
    };
    const auto revision = Field(before, "revision").text;
    Ask(app, command("unknown", R"(["scene_way"])", revision), "choice");
    for (const auto* keys : {"[]", R"(["scene_way","camera_height_cm"])", R"(["punch_on_b"])", R"(["scene_way","scene_way"])",
                             R"(["watch_buzz"])", R"(["immersive_climbing"])", R"([{"magazine_on_b":0}])"})
        Ask(app, command("immersive", keys, revision), "choice");
    Require(Read(path) == fit.Json(), "reject hidden, invalid, duplicate and already-matching fields as a unit");
    const auto choose = command("immersive", R"(["scene_way","magazine_on_b","auto_reload"])", revision);
    Ask(app, choose);
    fit.Set(Key::SceneWay, 2);
    fit.Set(Key::MagazineOnB, 1);
    fit.Set(Key::AutoReload, 0);
    Require(Read(path) == fit.Json(), "only selected fields change, including manual magazine ejection");
    Ask(app, choose, "changedfit");
    Ask(app, command("comfort", R"(["scene_way","wrist_always","watch_buzz","immersive_climbing"])", player::Revision(path)));
    fit.Set(Key::SceneWay, 1);
    fit.Set(Key::WristAlways, 1);
    fit.Set(Key::WatchBuzz, 1);
    fit.Set(Key::ImmersiveClimbing, 0);
    Require(Read(path) == fit.Json(), "keep an unchecked Always tutorial, B behavior, turn, height, picture and both scales");
}

void Exercise(const fs::path& root, bool serve) {
    const auto game = root / L"Jogo em português", saves = root / "Saves";
    documents = saves;
    const auto home = root / "Profile";
    desktop = root / "Desktop";
    chosen = game;
    steam_game = game;
    for (const auto& dir : {game, home, desktop}) player::Create(dir);
    const auto exe = game / "stand-in.exe", proxy = game / "version.dll";
    Save(exe, "abc");
    Save(game / "other.ini", "leave me");
    const auto first = player::Revision(exe);
    const auto modified = fs::last_write_time(exe);
    const ds2vr::Build builds[] = {{"1.0", 3, first}};
    bool running = false;
    std::uint64_t clock = 42'000;
    const auto bytes = player::Asset(101);
    Require(bytes.starts_with("MZ"), "embedded DLL");
    player::Files files{game, saves, home, L"stand-in.exe", L"version.dll", bytes, builds, [&] { return running; }};
    player::App app(files, {"NVIDIA GeForce test fixture", 16000, true, false}, [&] { return clock; });
    if (serve) {
        fs::create_directories((saves / kManual).parent_path());
        Save(saves / kManual, "one");
        fs::create_directories((saves / kCheckpoint).parent_path());
        Save((saves / kCheckpoint).parent_path() / "game_settings.cfg", "settings only");
        player::Serve(app, [](const std::wstring& url) { std::wcout << url << std::endl; }, StopRequested);
        Require(Read(saves / kManual) == "one", "the browser did not change any save");
        return;
    }
    Page(app);
    CachedGame(files);
    Comfort(files);
    Radeon(files);
    Ultra(files);
    Profile(app, home);
    Reports(app, files);
    const auto state = Ask(app, R"({"action":"browse"})");
    Require(Field(state, "version").text == "1.0" && Field(state, "dlss").text == "1.2.3" && Field(state, "registered").yes, "detected hardware and game");
    History(app, home);
    Ask(app, kInstall, "saves-unverified");
    fresh = true;
    Require(Field(Ask(app, kState), "empty_saves").yes && !Field(Ask(app, kInstall), "backed_up").yes,
            "verified first installation can install with no saves to copy");
    Require(fs::exists(proxy) && !fs::exists(home / "backups") && !fs::exists(saves), "no fabricated backup or save folder");
    const auto new_game = Ask(app, kState);
    const auto empty_check = R"({"action":"measure","game_revision":"0","page":"abababababababababababababababab","revision":")" +
                             Field(new_game, "revision").text + R"("})";
    Ask(app, empty_check, "measure-save");
    Require(!launches && !Field(new_game, "measure_save").yes && !fs::exists(home / "player-measure-request.txt"),
            "first play can start without arming a timed measurement during the introduction");
    Ask(app, kRemove);
    Save(saves, "not a save directory");
    Ask(app, kInstall, "saves-unavailable");
    Require(!fs::exists(proxy) && Read(saves) == "not a save directory", "a dubious save path is untouched");
    fs::remove(saves);
    player::Create(saves);
    Require(!Field(Ask(app, kInstall), "backed_up").yes, "an enumerated new empty save folder can install");
    Ask(app, kRemove);
    fs::create_directories((saves / kManual).parent_path());
    fs::create_directories((saves / kCheckpoint).parent_path());
    Save(saves / kManual, "one");
    Save(saves / kCheckpoint, "two");
    const auto locked = CreateFileW((saves / kCheckpoint).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Require(locked != INVALID_HANDLE_VALUE, "fake writer holds a save");
    Ask(app, kInstall, "saves-unavailable");
    CloseHandle(locked);
    const auto other_game = root / "Different game copy";
    player::Create(other_game);
    Save(other_game / "stand-in.exe", "abc");
    steam_game = other_game;
    Ask(app, kInstall, "steam-location");
    Require(!fs::exists(proxy), "a different Steam registration cannot install to the selected copy");
    steam_game = game;
    const auto saved = fs::last_write_time(saves / kManual);
    {
        // A failed Windows profile check must be distinguishable from a busy save or a first launch.
        auto unknown = files;
        unknown.saves.clear();
        player::App missing(unknown, {});
        const auto status = Ask(missing, kState);
        Require(Field(status, "missing_documents").yes && !Field(status, "saves").yes &&
                !Field(Ask(app, kState), "missing_documents").yes, "explain a missing Windows save location");
        Ask(missing, kInstall, "saves-unavailable");
        Require(!fs::exists(proxy) && !fs::exists(home / "backups"), "no install under an unverified profile");
    }
    Save(exe, "xyz");
    Ask(app, kInstall, "version");
    Save(exe, "abc");
    fs::last_write_time(exe, modified);
    Save(proxy, "someone else");
    Ask(app, kInstall, "occupied");
    Ask(app, kRemove, "foreign");
    Require(Read(proxy) == "someone else", "an existing proxy is untouched");
    fs::remove(proxy);
    running = true;
    Ask(app, kInstall, "running");
    running = false;
    Ask(app, kInstall);
    Require(Read(proxy, bytes.size()) == bytes && Backups(home) == 1, "verified install");
    Ask(app, kInstall, "occupied");
    Ask(app, R"({"action":"remove","game_revision":"0"})", "choice");
    ready = false;
    Ask(app, kPlay, "runtime");
    Require(!launches && Backups(home) == 1, "no attempt to launch with no runtime");
    ready = true;
    player::App editor(files, {}, [&] { return clock; });
    const auto idle = Ask(app, R"({"action":"busy"})");
    Require(!Field(idle, "record").yes && !Field(idle, "record_unavailable").yes, "the idle page reports the current mode");
    Ask(editor, R"({"action":"record","on":true,"always":true})");
    const auto changed = Ask(app, R"({"action":"busy"})");
    Require(Field(changed, "record").yes && Field(changed, "always").yes, "another window can enable every session");
    Ask(app, R"({"action":"play","game_revision":"0","expected_record":0})", "changedrecord");
    Ask(app, R"({"action":"prepare","game_revision":"0","expected_record":1})", "changedrecord");
    Ask(app, R"({"action":"measure","game_revision":"0","expected_record":0,"page":"abababababababababababababababab"})", "changedrecord");
    Ask(app, kPlay, "changedrecord");
    Require(!launches && Backups(home) == 1, "a stale page cannot start an unexpected recording");
    Ask(editor, R"({"action":"record","on":false})");
    Ask(app, R"({"action":"play","game_revision":"0","expected_record":2})", "changedrecord");
    const auto asked = Ask(app, R"({"action":"play","game_revision":"0","expected_record":0})");
    Require(Field(asked, "opening").yes && !Field(asked, "running").yes && Field(asked, "backed_up").yes && launches == 1 &&
            player::SameFolder(opened, game) && Backups(home) == 2, "play backs up the real local profiles before asking Steam");
    Require(!Field(asked, "game_detected").yes && !Field(asked, "launch_ended").yes,
            "Windows accepting the request does not prove any process or VR startup");
    player::App second(files, {}, [&] { return clock; });
    Require(Field(Ask(second, kState), "opening").yes, "another launcher sees the pending request");
    Ask(second, kPlay, "opening");
    Ask(second, kRemove, "opening");
    running = true;
    Ask(second, kRemove, "running");
    running = false;
    Require(launches == 1, "no duplicate request during the Steam handoff");
    Ask(second, kRemove, "opening");
    // A conservative lock, even for a real process in a different installation, cannot consume the timeout.
    const auto busy = R"({"action":"busy"})";
    running = true;
    for (const auto& image : {fs::path{}, other_game / "stand-in.exe", game / "other.ini"}) {
        observed_image = image;
        const auto guarded = Ask(app, busy);
        Require(Field(guarded, "running").yes && !Field(guarded, "game_detected").yes &&
                !Field(Ask(app, kState), "game_detected").yes && !Field(guarded, "launch_ended").yes,
                "an unreadable image, a different installation and a different file all hold the lock without claiming a start");
        Ask(app, kPlay, "running");
        Ask(app, kRemove, "running");
    }
    observed_image = other_game / "stand-in.exe";
    for (const auto query : {busy, kState}) {
        const auto reply = app.Action(query);
        Require(reply.find("Different game copy") == std::string::npos && reply.find("stand-in.exe") == std::string::npos,
                "the observed process path stays local to the check");
    }
    clock += 119'999;
    Require(!Field(Ask(app, busy), "launch_timeout").yes && Field(Ask(app, busy), "opening").yes,
            "the Steam handoff still has time to start");
    ++clock;
    Require(Field(Ask(app, busy), "launch_timeout").yes && Field(Ask(app, kState), "running").yes,
            "an unrelated process cannot silence the deadline or release the guard");
    Ask(app, kPlay, "running");
    running = false;
    observed_image.clear();
    Require(Field(Ask(app, busy), "launch_timeout").yes && Field(Ask(app, kState), "launch_timeout").yes &&
            !Field(Ask(app, kState), "opening").yes && launches == 1 && Backups(home) == 2,
            "unobserved Steam startup expires visibly without retrying the launch or backup");
    Require(!Field(Ask(second, kState), "launch_timeout").yes, "an unrelated launcher owns no timeout");
    const auto retry = Ask(app, kPlay);
    Require(!Field(retry, "launch_timeout").yes && Field(retry, "opening").yes && launches == 2,
            "an explicit retry gets a fresh waiting period");
    running = true;
    observed_image = exe;
    Require(Field(Ask(app, busy), "running").yes && Field(Ask(app, busy), "game_detected").yes &&
            Field(Ask(app, kState), "game_detected").yes, "only the process in the selected installation confirms startup");
    running = false;
    observed_image.clear();
    Require(Field(Ask(app, busy), "launch_ended").yes && Field(Ask(app, kState), "opening").yes,
            "a short-lived process that exits does not start a new wait or release the handoff lock");
    Ask(app, kPlay, "opening");
    clock += 120'000;
    Require(!Field(Ask(app, busy), "launch_timeout").yes && !Field(Ask(app, busy), "launch_ended").yes && launches == 2,
            "a detected process cannot time out later");
    {
        const player::ActionLock other_action(home);
        Ask(second, kRemove, "launcher-busy");
    }
    ExternalProfiles(files);
    Ask(app, kRemove);
    Require(!fs::exists(proxy) && std::distance(fs::directory_iterator(game), fs::directory_iterator{}) == 2 &&
            Read(game / "other.ini") == "leave me" && player::Revision(exe) == first && fs::last_write_time(exe) == modified,
            "game restored");
    Require(Read(saves / kManual) == "one" && Read(saves / kCheckpoint) == "two" &&
            fs::last_write_time(saves / kManual) == saved, "both saves intact");
    Handoff(files);
    Safeguards(files);
    SteamDuringBackup(files);
    Calibration(files);
    TargetChange(files);
}

}  // namespace

int main(int argc, char** argv) try {
    const std::string_view option = argc == 2 ? argv[1] : "";
    Require(argc == 1 || option == "--serve" || option == "--package", "expected --serve or --package");
    if (option == "--package") CheckPackage();
    // The build tree can itself be reached through a junction. Use its real location in all three fake paths.
    const auto parent = fs::canonical(fs::path(loadertest::PathOf(nullptr)).parent_path());
    const auto root = parent / (L"stand-in-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    Require(fs::create_directory(root), "new test folder");
    StartupModes();
    PlayerWindow();
    SteamRegistration(root);
    Exercise(root, option == "--serve");
    Require(root.parent_path() == parent && player::Directory(root), "cleanup belongs to this run");
    fs::remove_all(root);
    return 0;
} catch (const std::exception& e) {
    loadertest::Fail(e.what());
}
