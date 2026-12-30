// Installation owns exactly one file. Never replace another mod, even if the user clicked twice or another
// installer got there while the saves were being copied. Each verified backup is readable without this program.
#include "files.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cwchar>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

#include "loader/player_fields.h"
#include "loader/sha256.h"

namespace player {
namespace {

using Error = std::runtime_error;

std::string Hash(const fs::path& path) {
    std::string hash;
    DWORD error = 0;
    if (!Regular(path) || !ds2vr::Sha256Hex(path.c_str(), hash, error)) throw Error("read");
    return hash;
}

bool Missing(const fs::path& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    const auto error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

void Closed(const Files& files) {
    if (!files.running || files.running()) throw Error("running");
}

// Open every parent from the drive down. Avoid network paths, shortcuts, junctions and recursive backups.
void Local(const fs::path& path) {
    if (path.root_name().native().size() != 2 || !path.is_absolute() || path.lexically_normal() != path ||
        GetDriveTypeW(path.root_path().c_str()) == DRIVE_REMOTE) throw Error("path");
    fs::path current = path.root_path();
    for (const auto& component : path.relative_path()) {
        current /= component;
        if (!Directory(current)) throw Error("path");
    }
}

bool Within(const fs::path& path, const fs::path& root) {
    auto part = path.begin();
    for (const auto& wanted : root) {
        if (part == path.end() || _wcsicmp(part->c_str(), wanted.c_str()) != 0) return false;
        ++part;
    }
    return true;
}

std::wstring Stamp() {
    static std::atomic<unsigned> sequence = 0;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t text[80]{};
    std::swprintf(text, std::size(text), L"%04u%02u%02u-%02u%02u%02u-%03u-%lu", now.wYear, now.wMonth, now.wDay,
                  now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, GetCurrentProcessId());
    return std::wstring(text) + L"-" + std::to_wstring(++sequence);
}

struct Entry {
    fs::file_time_type changed;
    std::uint64_t size;
    std::string hash;
    bool operator==(const Entry&) const = default;
};
using Inventory = std::map<fs::path, Entry>;

bool WriteAll(HANDLE file, std::string_view data) {
    DWORD written = 0;
    return data.size() <= MAXDWORD && WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
           written == data.size() && FlushFileBuffers(file);
}

// A new file first. No replacement of a foreign target or writing through an existing link.
void WriteNew(const fs::path& path, std::string_view data) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw Error("write");
    if (!WriteAll(file, data)) {
        CloseHandle(file);
        DeleteFileW(path.c_str());
        throw Error("write");
    }
    CloseHandle(file);
}

class Held {
public:
    explicit Held(const fs::path& path, DWORD access = GENERIC_READ, DWORD creation = OPEN_EXISTING)
        : file_(CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr, creation, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {}
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    ~Held() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }
    explicit operator bool() const { return file_ != INVALID_HANDLE_VALUE; }

    bool Ordinary(BY_HANDLE_FILE_INFORMATION& info) const {
        return file_ != INVALID_HANDLE_VALUE && GetFileType(file_) == FILE_TYPE_DISK && GetFileInformationByHandle(file_, &info) &&
               info.nNumberOfLinks == 1 && !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    }

    bool Equals(std::string_view bytes) const {
        BY_HANDLE_FILE_INFORMATION info{};
        if (!Ordinary(info) || info.nFileSizeHigh || info.nFileSizeLow != bytes.size()) return false;
        std::array<char, 32768> buffer;
        while (!bytes.empty()) {
            const auto wanted = static_cast<DWORD>(std::min(bytes.size(), buffer.size()));
            DWORD read = 0;
            if (!ReadFile(file_, buffer.data(), wanted, &read, nullptr) || read != wanted || bytes.substr(0, read) != std::string_view(buffer.data(), read))
                return false;
            bytes.remove_prefix(read);
        }
        return true;
    }
    Installation Inspect(const Files& files) const {
        if (Equals(files.payload)) return {Installed::Ours};
        BY_HANDLE_FILE_INFORMATION info{};
        if (!Ordinary(info) || info.nFileSizeHigh || !ds2vr::SizeIsKnown(files.previous, info.nFileSizeLow))
            return {Installed::Other};
        // Equals may have read the beginning of a same-size build. Hash from byte zero on this handle.
        std::string hash;
        DWORD error = 0;
        if (ds2vr::Sha256HandleHex(file_, hash, error)) {
            if (const auto* old = ds2vr::Identify(files.previous, info.nFileSizeLow, hash))
                return {Installed::Previous, old->version};
        }
        return {Installed::Other};
    }
    void WriteAndCheck(std::string_view bytes) {
        if (!WriteAll(file_, bytes) || !SetFilePointerEx(file_, {}, nullptr, FILE_BEGIN) || !Equals(bytes)) throw Error("write");
    }
    void InstallAs(const fs::path& path) {
        // Rename the very handle we wrote and checked. Never replace an existing destination.
        if (path.native().size() > 32767) throw Error("path");
        const auto length = static_cast<DWORD>(path.native().size() * sizeof(wchar_t));
        std::vector<std::byte> data(sizeof(FILE_RENAME_INFO) + length);
        auto* name = reinterpret_cast<FILE_RENAME_INFO*>(data.data());
        name->ReplaceIfExists = FALSE;
        name->RootDirectory = nullptr;
        name->FileNameLength = length;
        std::memcpy(name->FileName, path.c_str(), length);
        if (!SetFileInformationByHandle(file_, FileRenameInfo, name, static_cast<DWORD>(data.size()))) throw Error("occupied");
    }
    void Remove() {
        FILE_DISPOSITION_INFO info{TRUE};
        if (!SetFileInformationByHandle(file_, FileDispositionInfo, &info, sizeof info)) throw Error("write");
    }

private:
    HANDLE file_;
};

void CheckDocuments(const Files& files) {
    const auto current = Documents();
    if (current.empty() || current != files.saves) throw Error("saves-unavailable");
}

void SaveRoots(const Files& files) {
    CheckDocuments(files);
    Local(files.home);
    Local(files.saves.parent_path());
    if (Within(files.home, files.saves) || Within(files.saves, files.home) || (!files.game.empty() &&
        (Within(files.home, files.game) || Within(files.game, files.home) || Within(files.saves, files.game) ||
         Within(files.game, files.saves)))) throw Error("path");
}

bool SteamProfile(std::wstring_view name) {
    return name.size() == 17 && name.find_first_not_of(L"0123456789") == name.npos;
}

Inventory Snapshot(const fs::path& root, bool hashes, std::size_t* profiles = nullptr,
                   const Progress& progress = {}, std::size_t expected = 0) {
    Inventory files;
    // A missing leaf in a readable, verified parent is different from a path we could not inspect.
    if (Missing(root)) {
        Local(root.parent_path());
        static_cast<void>(fs::directory_iterator(root.parent_path()));
        if (Missing(root)) return files;
    }
    Local(root);
    for (const auto& item : fs::recursive_directory_iterator(root)) {
        const auto& path = item.path();
        if (Directory(path)) {
            if (profiles && path.parent_path() == root && SteamProfile(path.filename().native())) ++*profiles;
            continue;
        }
        Held stable(path);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!stable.Ordinary(info)) throw Error("saves-unavailable");
        const auto time = fs::last_write_time(path);
        const auto size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        files.emplace(path.lexically_relative(root), Entry{time, size, hashes ? Hash(path) : std::string()});
        if (time != fs::last_write_time(path)) throw Error("changed");
        if (expected) {
            if (files.size() > expected) throw Error("changed");
            progress("verify", files.size(), expected);
        }
    }
    return files;
}

// The backup keeps every file. Only a nonempty native slot beneath a Steam profile establishes local progress.
SaveData Contents(const Inventory& files, std::size_t profiles) {
    if (files.empty()) return SaveData::Empty;
    bool unverified = false;
    std::size_t with_slots = 0;
    const fs::path* previous = nullptr;
    for (const auto& [name, entry] : files) {
        if (_wcsicmp(name.extension().c_str(), L".dat")) continue;
        const bool profile = SteamProfile(name.parent_path().native());
        const auto stem = name.stem().wstring();
        for (const std::wstring_view kind : {L"manualsave", L"autosave", L"checkpointsave"}) {
            if (_wcsnicmp(stem.c_str(), kind.data(), kind.size())) continue;
            const auto number = std::wstring_view(stem).substr(kind.size());
            if (profile && entry.size && !number.empty() && number.find_first_not_of(L"0123456789") == number.npos) {
                // Inventory is sorted by path. Count each directory once, without keeping a list of accounts.
                if (!previous || previous->parent_path() != name.parent_path()) ++with_slots;
                previous = &name;
                break;
            }
            unverified = true;
        }
        // An unrecognised data file within a profile may be a slot from another build.
        unverified = unverified || profile;
    }
    if (with_slots) return with_slots < profiles ? SaveData::Mixed : SaveData::Present;
    return unverified ? SaveData::Unverified : SaveData::Metadata;
}

constexpr std::wstring_view kLaunchRequest = L"launch-pending.txt";
constexpr std::uint64_t kSteamHandoffMs = 120'000;

struct VdfField {
    std::string key, text;
    bool group = false;
    std::vector<VdfField> fields;

    const VdfField* Find(std::string_view name) const {
        const auto found = std::ranges::find_if(fields, [&](const VdfField& item) { return item.key == name; });
        return found == fields.end() ? nullptr : &*found;
    }
    std::string_view Text(std::string_view name) const {
        const auto* field = Find(name);
        return field && !field->group ? std::string_view(field->text) : std::string_view();
    }
};

class Vdf {
public:
    explicit Vdf(std::string_view text) : text_(text) {
        if (text_.starts_with("\xef\xbb\xbf")) text_.remove_prefix(3);
    }
    VdfField Read() { return Group({}, 0); }

private:
    void Skip() {
        while (!text_.empty()) {
            if (std::isspace(static_cast<unsigned char>(text_.front()))) text_.remove_prefix(1);
            else if (text_.starts_with("//")) text_.remove_prefix(std::min(text_.find('\n'), text_.size()));
            else break;
        }
    }

    std::string Quoted() {
        if (text_.empty() || text_.front() != '"') throw Error("steam");
        text_.remove_prefix(1);
        std::string word;
        while (!text_.empty()) {
            const char c = text_.front();
            text_.remove_prefix(1);
            if (c == '"') return word;
            if (c == '\\' && !text_.empty() && (text_.front() == '\\' || text_.front() == '"')) {
                word += text_.front();
                text_.remove_prefix(1);
            } else word += c;
        }
        throw Error("steam");
    }

    VdfField Group(std::string key, unsigned depth) {
        if (depth > 8) throw Error("steam");
        VdfField result{std::move(key), {}, true, {}};
        for (;;) {
            Skip();
            if (!depth && text_.empty()) return result;
            if (depth && text_.starts_with('}')) {
                text_.remove_prefix(1);
                return result;
            }
            auto name = Quoted();
            for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (result.Find(name)) throw Error("steam");
            Skip();
            if (text_.starts_with('{')) {
                text_.remove_prefix(1);
                result.fields.push_back(Group(std::move(name), depth + 1));
            } else result.fields.push_back({std::move(name), Quoted(), false, {}});
        }
    }

    std::string_view text_;
};

bool Digits(std::string_view name) {
    return !name.empty() && name.find_first_not_of("0123456789") == name.npos;
}

bool NoLocalSteamData(const fs::path& root, std::string_view app) try {
    const auto users = root / "userdata";
    if (Missing(users)) {
        static_cast<void>(fs::directory_iterator(root));
        if (Missing(users)) return true;
    }
    Local(users);
    for (const auto& entry : fs::directory_iterator(users)) {
        const auto& folder = entry.path();
        if (!Digits(folder.filename().string())) continue;
        Local(folder);
        const auto games = folder / app;
        if (!Snapshot(games, false).empty()) return false;
    }
    return true;
} catch (const std::exception&) {
    return false;
}

}  // namespace

void RequireLocal(const fs::path& directory) { Local(directory); }

std::string Revision(const fs::path& path) {
    return Missing(path) ? "absent" : Hash(path);
}

bool Regular(const fs::path& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE));
}

bool Directory(const fs::path& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

void Create(const fs::path& path) {
    if (!Directory(path) && !CreateDirectoryW(path.c_str(), nullptr)) throw Error("write");
}

bool SameFolder(const fs::path& first, const fs::path& second) noexcept try {
    if (first.empty() || second.empty()) return false;
    Local(first);
    Local(second);
    return fs::equivalent(first, second);
} catch (const std::exception&) {
    return false;
}

fs::path DecodePath(std::string_view text) {
    if (text.empty() || text.size() > 32767 || text.find('\0') != text.npos) return {};
    std::wstring result(text.size(), L' ');
    const int length = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), length);
    if (!count) return {};
    result.resize(static_cast<std::size_t>(count));
    return fs::path(result).make_preferred();
}

SteamInstall FindSteamInstall(const fs::path& root, std::string_view app, std::wstring_view executable) noexcept try {
    if (!Digits(app)) return {};
    Local(root);
    std::vector<fs::path> libraries{root}, registered;
    const auto list = root / "steamapps" / "libraryfolders.vdf";
    if (!Missing(list)) {
        const auto text = Read(list);
        const auto parsed = Vdf(text).Read();
        const auto* folders = parsed.Find("libraryfolders");
        if (!folders || !folders->group) return {};
        for (const auto& entry : folders->fields) {
            if (!Digits(entry.key)) continue;
            const auto path = DecodePath(entry.group ? entry.Text("path") : std::string_view(entry.text));
            if (path.empty()) return {};
            libraries.push_back(path);
            if (const auto* apps = entry.Find("apps"); apps && apps->Find(app)) registered.push_back(path);
        }
    }
    SteamInstall install;
    std::string manifest_name = "appmanifest_";
    manifest_name += app;
    manifest_name += ".acf";
    for (const auto& folder : registered.empty() ? libraries : registered) {
        const auto steamapps = folder / "steamapps";
        const auto file = steamapps / manifest_name;
        if (Missing(file)) continue;
        Local(steamapps);
        const auto text = Read(file);
        const auto parsed = Vdf(text).Read();
        const auto* manifest = parsed.Find("appstate");
        if (!manifest || manifest->Text("appid") != app) return {};
        const auto leaf = DecodePath(manifest->Text("installdir"));
        if (leaf.empty() || leaf != leaf.filename() || leaf == L"." || leaf == L"..") return {};
        const auto game = steamapps / "common" / leaf;
        Local(game);
        if (!Regular(game / executable) || (!install.game.empty() && !SameFolder(install.game, game))) return {};
        // An incomplete manifest establishes the folder, but not that this is a first launch.
        install = {game, manifest->Text("lastplayed") == "0"};
    }
    install.fresh = install.fresh && NoLocalSteamData(root, app);
    return install;
} catch (const std::exception&) {
    return {};
}

ActionLock::ActionLock(const fs::path& home) : file_(INVALID_HANDLE_VALUE) {
    Local(home);
    file_ = CreateFileW((home / "player.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        throw Error(error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION ? "launcher-busy" : "path");
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(file_) != FILE_TYPE_DISK || !GetFileInformationByHandle(file_, &info) || info.nNumberOfLinks != 1 ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(file_);
        throw Error("path");
    }
}

ActionLock::~ActionLock() { CloseHandle(file_); }

std::string Read(const fs::path& path, std::uintmax_t limit) {
    if (Missing(path)) return {};
    if (!Regular(path) || fs::file_size(path) > limit) throw Error("read");
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw Error("read");
    std::string text{std::istreambuf_iterator<char>(stream), {}};
    if (stream.bad() || text.size() > limit) throw Error("read");
    return text;
}

void Save(const fs::path& path, std::string_view text, bool replace) {
    if (!Missing(path) && !Regular(path)) throw Error("path");
    const auto temporary = path.parent_path() / (Stamp() + L".new");
    WriteNew(temporary, text);
    const DWORD flags = replace ? MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH : MOVEFILE_WRITE_THROUGH;
    if (!MoveFileExW(temporary.c_str(), path.c_str(), flags)) {
        DeleteFileW(temporary.c_str());
        throw Error("write");
    }
}

LaunchPhase LaunchState(const fs::path& home, std::uint64_t now) noexcept try {
    const auto path = home / kLaunchRequest;
    if (Missing(path)) return LaunchPhase::Idle;
    const auto text = Read(path, 40);
    std::uint64_t issued = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), issued);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return LaunchPhase::Unavailable;
    return now >= issued && now - issued < kSteamHandoffMs ? LaunchPhase::Requested : LaunchPhase::Idle;
} catch (const std::exception&) {
    return LaunchPhase::Unavailable;
}

void MarkLaunch(const fs::path& home, std::uint64_t now) { Save(home / kLaunchRequest, std::to_string(now)); }

void ForgetLaunch(const fs::path& home) noexcept try {
    DeleteFileW((home / kLaunchRequest).c_str());
} catch (const std::exception&) {
    // A request that cannot be cleared still expires by itself.
}

Last LastSession(const fs::path& home, std::string_view started) {
    Last last;
    const auto file = home / "ds2vr.log";
    if (!Regular(file)) return last;
    std::ifstream input(file, std::ios::binary);
    if (!input) return last;
    last.recorded = true;
    std::size_t total = 0;
    for (std::string line; total < 32'000'000 && std::getline(input, line);) {
        total += line.size() + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 26 || line.front() != '[' || std::string_view(line).substr(24, 2) != "] ") continue;
        if (!started.empty() && std::string_view(line).substr(0, 26) < started) continue;
        if (!input.eof()) last.stereo.Read(std::string_view(line).substr(26));  // ignore an unfinished live write
        const auto value = [&](std::string_view key, int minimum, int maximum, int& target) {
            auto text = std::string_view(line).substr(26);
            if (!text.starts_with(key)) return;
            text.remove_prefix(key.size());
            int number = 0;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
            if (parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && number >= minimum && number <= maximum) target = number;
        };
        value("display Hz ", started.empty() ? 1 : 0, 250, last.hz);
        value("tracked controllers ", 0, 2, last.controllers);
        value("VR: controller inputs ", 0, 65535, last.control_inputs);
        auto pixels = std::string_view(line).substr(26);
        if (!input.eof() && pixels == "VR: stereo input native") last.native_input = true;
        if (!input.eof() && pixels == "VR: stereo input reduced") last.native_input = false;
        constexpr std::string_view label = "eye resolution ";
        if (input.eof() || !pixels.starts_with(label)) continue;
        pixels.remove_prefix(label.size());
        const bool capped = pixels.ends_with(ds2vr::kPicoResolution);
        if (capped) pixels.remove_suffix(ds2vr::kPicoResolution.size());
        const auto dimension = [&](int& target, bool final = false) {
            const auto end = pixels.data() + pixels.size();
            const auto parsed = std::from_chars(pixels.data(), end, target);
            if (parsed.ec != std::errc{} || target < 1 || target > 20'000) return false;
            if (final) return parsed.ptr == end;
            if (parsed.ptr == end || *parsed.ptr != ' ') return false;
            pixels.remove_prefix(static_cast<std::size_t>(parsed.ptr - pixels.data()) + 1);
            return true;
        };
        Last next = last;
        if (!dimension(next.eye_width) || !dimension(next.eye_height) ||
            !dimension(next.drawn_width) || !dimension(next.drawn_height, true)) continue;
        if (capped && !ds2vr::FitsPicoLimit(next.eye_width, next.eye_height, next.drawn_width, next.drawn_height)) continue;
        next.pico_limit = capped ? 60 : 0;
        last = next;
    }
    return last;
}

std::string Files::GameVersion() const {
    if (game.empty() || !Directory(game) || !Regular(game / executable)) return {};
    Local(game);
    const auto program = game / executable;
    const auto size = fs::file_size(program);
    if (ds2vr::SizeIsKnown(builds, size)) {
        if (const auto* build = ds2vr::Identify(builds, size, Hash(program))) return std::string(build->version);
    }
    return {};
}

Installation Files::State() const {
    if (game.empty() || Missing(game / proxy)) return {};
    if (payload.empty() || !Regular(game / proxy)) return {Installed::Other};
    return Held(game / proxy).Inspect(*this);
}

void Files::Ready() const {
    Closed(*this);
    if (payload.empty() || GameVersion().empty()) throw Error("version");
}

SaveData Files::Saves() const noexcept try {
    SaveRoots(*this);
    std::size_t profiles = 0;
    const auto inventory = Snapshot(saves, false, &profiles);
    return Contents(inventory, profiles);
} catch (const std::exception&) {
    return SaveData::Unavailable;
}

void Files::CheckReportFolder(const fs::path& destination) const {
    Local(home);
    Local(destination);
    // Desktop may be redirected. Never put the report into a game installation, saved progress or a backup.
    if ((!game.empty() && Within(destination, game)) || (!saves.empty() && Within(destination, saves)) ||
        Within(destination, home / "backups")) throw Error("report-folder");
}

namespace {

struct Backup {
    Inventory original;
    fs::path folder;

    // Recheck after the executable, DLL and Steam registration. A sync can even preserve size and timestamp.
    void Confirm(const Files& files) const {
        SaveRoots(files);
        if ((!folder.empty() && Snapshot(folder, true) != original) || Snapshot(files.saves, true) != original)
            throw Error("changed");
        Closed(files);
        CheckDocuments(files);
    }
};

Backup CopySaves(const Files& files, SaveData expected, const Progress& progress) {
    progress("read");
    Closed(files);
    SaveRoots(files);
    const auto& saves = files.saves;
    std::size_t profiles = 0;
    auto before = Snapshot(saves, true, &profiles);
    if (Contents(before, profiles) != expected) throw Error("changed");
    if (before.empty()) {
        Closed(files);
        return {};
    }
    progress("copy", 0, before.size());
    const auto store = files.home / "backups";
    Create(store);
    const auto stamp = Stamp();
    const auto temp = store / (stamp + L".partial");
    const auto complete = store / stamp;
    if (!CreateDirectoryW(temp.c_str(), nullptr)) throw Error("write");
    std::size_t copied = 0;
    for (const auto& [path, file] : before) {
        const auto to = temp / path;
        fs::create_directories(to.parent_path());
        Held stable(saves / path);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!stable.Ordinary(info)) throw Error("saves-unavailable");
        if (!CopyFileW((saves / path).c_str(), to.c_str(), TRUE)) throw Error("backup");
        if (fs::last_write_time(to) != file.changed) throw Error("backup");
        progress("copy", ++copied, before.size());
    }
    progress("verify", 0, before.size());
    if (Snapshot(temp, true, nullptr, progress, before.size()) != before || Snapshot(saves, true) != before) throw Error("changed");
    Closed(files);
    if (!MoveFileW(temp.c_str(), complete.c_str())) throw Error("backup");
    return {std::move(before), complete};
}

}  // namespace

void Files::Install(SaveData expected, const std::function<void()>& verify, const Progress& progress) const {
    Ready();
    if (State().kind != Installed::Missing) throw Error("occupied");
    const auto backup = CopySaves(*this, expected, progress);
    progress("install");
    const Held program(game / executable);
    if (!program) throw Error("read");
    Ready();
    const auto temp = game / (L"ds2vr-" + Stamp() + L".partial");
    Held file(temp, GENERIC_READ | GENERIC_WRITE | DELETE, CREATE_NEW);
    if (!file) throw Error("write");
    try {
        file.WriteAndCheck(payload);
        verify();
        backup.Confirm(*this);
        // Steam can record previous play while the local files are being checked.
        if (expected == SaveData::Empty || expected == SaveData::Metadata) verify();
        file.InstallAs(game / proxy);
    } catch (...) {
        file.Remove();
        throw;
    }
}

void Files::Remove(std::string_view previous_build) const {
    Closed(*this);
    Local(game);
    // Removal still works after a game update. Delete on the handle just compared, never by a path checked earlier.
    if (!Regular(game / executable) || !Regular(game / proxy) || payload.empty()) throw Error("foreign");
    {
        Held file(game / proxy, GENERIC_READ | DELETE);
        const auto found = file.Inspect(*this);
        const auto expected = previous_build.empty() ? Installed::Ours : Installed::Previous;
        if (found.kind != expected || found.previous_build != previous_build) throw Error("foreign");
        Closed(*this);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!file.Ordinary(info)) throw Error("foreign");
        file.Remove();
    }
    // Windows may defer deletion while a reader is still open. Never retry by name.
    if (!Missing(game / proxy)) throw Error("verify-remove");
}

void Files::Play(SaveData expected, const std::function<void()>& verify, const std::function<void()>& launch,
                 const Progress& progress) const {
    Ready();
    if (State().kind != Installed::Ours) throw Error("foreign");
    const auto backup = CopySaves(*this, expected, progress);
    // Hold both files through the last save check and the call that hands the request to Steam.
    const Held program(game / executable), file(game / proxy);
    if (!program) throw Error("read");
    Ready();
    if (!file.Equals(payload)) throw Error("foreign");
    verify();
    backup.Confirm(*this);
    launch();
}

}  // namespace player
