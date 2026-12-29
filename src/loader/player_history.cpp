#include "loader/player_history.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <memory>
#include <utility>
#include <vector>

namespace ds2vr {
namespace {
namespace fs = std::filesystem;

bool Home(const fs::path& path) {
    const auto a = GetFileAttributesW(path.c_str());
    return path.is_absolute() && a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool Ordinary(HANDLE handle, BY_HANDLE_FILE_INFORMATION& info) {
    return handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_DISK && GetFileInformationByHandle(handle, &info) &&
           info.nNumberOfLinks == 1 && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
           !info.nFileSizeHigh;
}

std::uint64_t Number(DWORD high, DWORD low) {
    return (static_cast<std::uint64_t>(high) << 32) | low;
}

std::wstring When() {
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = Number(now.dwHighDateTime, now.dwLowDateTime);
    static std::atomic<std::uint64_t> last{};
    auto old = last.load();
    while (!last.compare_exchange_weak(old, (std::max)(old + 1, ticks))) {}
    const auto at = (std::max)(old + 1, ticks);
    now = {static_cast<DWORD>(at), static_cast<DWORD>(at >> 32)};
    SYSTEMTIME date{};
    FileTimeToSystemTime(&now, &date);
    return std::format(L"{:04}{:02}{:02}-{:02}{:02}{:02}-{:07}-{:010}", date.wYear, date.wMonth, date.wDay,
                       date.wHour, date.wMinute, date.wSecond, at % 10'000'000, GetCurrentProcessId());
}

// A different file cannot be substituted after inspection. Never replace the destination.
bool RenameMarker(HANDLE file, const fs::path& path) {
    if (path.native().size() > 32767) return false;
    const auto length = static_cast<DWORD>(path.native().size() * sizeof(wchar_t));
    std::vector<BYTE> data(sizeof(FILE_RENAME_INFO) + length);
    auto* name = reinterpret_cast<FILE_RENAME_INFO*>(data.data());
    name->ReplaceIfExists = FALSE;
    name->RootDirectory = nullptr;
    name->FileNameLength = length;
    std::memcpy(name->FileName, path.c_str(), length);
    return SetFileInformationByHandle(file, FileRenameInfo, name, static_cast<DWORD>(data.size())) != FALSE;
}

bool Named(std::wstring_view name) {
    constexpr std::wstring_view shape = L"headset-########-######-#######-##########-######.jsonl";
    if (name.size() != shape.size()) return false;
    for (std::size_t i = 0; i < name.size(); ++i)
        if (shape[i] == L'#' ? name[i] < L'0' || name[i] > L'9' : name[i] != shape[i]) return false;
    return true;
}

}  // namespace

unsigned RecordMode(const fs::path& home, bool consume, bool* failed) {
    if (failed) *failed = true;
    if (!Home(home)) return 0;
    const auto path = home / "record-next";
    // Launcher reads can overlap the game's claim. Only one game can claim the same request.
    const DWORD share = FILE_SHARE_READ | (consume ? 0 : FILE_SHARE_DELETE);
    const HANDLE in = CreateFileW(path.c_str(), GENERIC_READ | (consume ? DELETE : 0), share, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (in == INVALID_HANDLE_VALUE) {
        if (failed && GetLastError() == ERROR_FILE_NOT_FOUND) *failed = false;
        return 0;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    char value{};
    DWORD got{};
    const bool valid = Ordinary(in, info) && info.nFileSizeLow == 1 && ReadFile(in, &value, 1, &got, nullptr) && got == 1;
    unsigned mode = valid && value == '2' ? 2u : valid && value == '1' ? 1u : 0u;
    if (mode == 1 && consume) {
        FILE_DISPOSITION_INFO remove{TRUE};
        if (!SetFileInformationByHandle(in, FileDispositionInfo, &remove, sizeof remove)) mode = 0;
    }
    CloseHandle(in);
    if (failed) *failed = mode == 0;
    return mode;
}

bool SetRecordMode(const fs::path& home, unsigned mode) {
    if (!Home(home) || mode > 2) return false;
    const auto path = home / "record-next";
    const char value = mode == 2 ? '2' : '1';
    const auto write = [value](HANDLE file) {
        DWORD done{};
        return WriteFile(file, &value, 1, &done, nullptr) && done == 1;
    };
    FILE_DISPOSITION_INFO remove{TRUE};
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    const auto existing = CreateFileW(path.c_str(), GENERIC_READ | DELETE | (mode ? GENERIC_WRITE : 0), FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (existing == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    } else {
        const Handle held(existing, CloseHandle);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!Ordinary(existing, info)) return false;
        char old{};
        DWORD got{};
        if (info.nFileSizeLow == 1 && (!ReadFile(existing, &old, 1, &got, nullptr) || got != 1)) return false;
        if (old == '1' || old == '2') {
            if (!mode) return SetFileInformationByHandle(existing, FileDispositionInfo, &remove, sizeof remove) != FALSE;
            return old == value || (SetFilePointerEx(existing, {}, nullptr, FILE_BEGIN) && write(existing));
        }
        // Only an explicit choice can move an unrecognised marker out of the way.
        if (!RenameMarker(existing, home / (L"record-next-" + When() + L".bak"))) return false;
    }
    if (!mode) return true;
    const auto temp = home / (When() + L".request");
    const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_FLAG_WRITE_THROUGH, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const Handle held(file, CloseHandle);
    if (write(file) && RenameMarker(file, path)) return true;
    SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof remove);
    return false;
}

std::wstring_view RecordingSession(std::wstring_view part) {
    constexpr std::wstring_view suffix = L"-######.jsonl";
    return Named(part) ? part.substr(0, part.size() - suffix.size()) : std::wstring_view{};
}

fs::path LastRecording(const fs::path& home, std::wstring_view session) {
    if (!Home(home)) return {};
    // A bounded report uses one part only. Older recordings and parts are never removed.
    std::wstring newest;
    WIN32_FIND_DATAW data{};
    HANDLE scan = FindFirstFileW((home / "headset-*.jsonl").c_str(), &data);
    if (scan != INVALID_HANDLE_VALUE) {
        do {
            const auto part_session = RecordingSession(data.cFileName);
            if (!(data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) && data.nFileSizeLow &&
                !data.nFileSizeHigh && data.nFileSizeLow <= PlayerHistory::limit && !part_session.empty() &&
                (session.empty() || session == part_session) && newest < data.cFileName)
                newest = data.cFileName;
        } while (FindNextFileW(scan, &data));
        FindClose(scan);
    }
    if (!newest.empty()) return home / newest;
    return session.empty() ? home / "headset.jsonl" : fs::path{};
}

PlayerHistory::PlayerHistory(const fs::path& home, std::uint64_t maximum)
    : home_(home), prefix_(L"headset-" + When()), maximum_((std::min)(maximum, limit)) {}

namespace {

constexpr wchar_t kPendingSession[] = L"record-session.pending";
constexpr wchar_t kLastSession[] = L"record-session";
constexpr auto kKeySize = std::wstring_view(L"headset-########-######-#######-##########").size();
using ReceiptHandle = std::unique_ptr<void, decltype(&CloseHandle)>;

std::wstring ReadKey(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info{};
    std::wstring key(kKeySize, L'\0');
    const auto bytes = static_cast<DWORD>(key.size() * sizeof(wchar_t));
    DWORD read{};
    if (!Ordinary(handle, info) || info.nFileSizeLow != bytes ||
        !ReadFile(handle, key.data(), bytes, &read, nullptr) || read != bytes ||
        RecordingSession(key + L"-000001.jsonl") != key) return {};
    return key;
}

}  // namespace

// Even when recording is off, a player session supersedes the previous recording.
// The short log may not have rotated. Keep a separate receipt and block automatic export
// during an incomplete update. A stale empty guard is reusable after a crash.
bool PlayerHistory::BeginSession() const noexcept try {
    if (!Home(home_)) return false;
    const auto pending = home_ / kPendingSession;
    const auto current = home_ / kLastSession;
    const HANDLE guard = CreateFileW(pending.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_ALWAYS,
                                     FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const ReceiptHandle held(guard == INVALID_HANDLE_VALUE ? nullptr : guard, CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (held && (!Ordinary(guard, info) || info.nFileSizeLow)) return false;
    if (!held && (GetFileAttributesW(pending.c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)) return false;

    // If a full directory cannot allocate the guard, still invalidate an existing receipt
    // through its own exclusive handle. Never truncate a file with an unknown format.
    for (int attempt = 0; attempt != 2; ++attempt) {
        const HANDLE file = CreateFileW(current.c_str(), GENERIC_READ | GENERIC_WRITE | (held ? DELETE : 0), 0, nullptr, OPEN_ALWAYS,
                                        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        const bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
        const ReceiptHandle receipt(file, CloseHandle);
        if (!Ordinary(file, info)) return false;
        if (existing && info.nFileSizeLow && ReadKey(file).empty()) {
            if (!held || attempt || !RenameMarker(file, home_ / (L"record-session-" + When() + L".bak"))) return false;
            continue;
        }
        if (!SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) || !SetEndOfFile(file)) return false;
        DWORD written{};
        const auto bytes = static_cast<DWORD>(prefix_.size() * sizeof(wchar_t));
        if (!WriteFile(file, prefix_.data(), bytes, &written, nullptr) || written != bytes) return false;
        FILE_DISPOSITION_INFO done{TRUE};
        if (held) return SetFileInformationByHandle(guard, FileDispositionInfo, &done, sizeof done) != FALSE;
        return GetFileAttributesW(pending.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    return false;
} catch (...) { return false; }

std::optional<std::wstring> ReportSession(const fs::path& home) {
    if (!Home(home)) return std::nullopt;
    const auto pending = home / kPendingSession;
    const auto ready = [&] {
        return GetFileAttributesW(pending.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
    };
    if (!ready()) return std::nullopt;
    const HANDLE file = CreateFileW((home / kLastSession).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND && ready()) return std::wstring{};  // pre-receipt version
        return std::nullopt;
    }
    const ReceiptHandle hold(file, CloseHandle);
    const auto key = ReadKey(file);
    if (key.empty() || !ready()) return std::nullopt;
    return key;
}

bool PlayerHistory::Append(std::string_view line, RecordingLine* written) {
    if (line.empty() || line.back() != '\n' || line.size() > maximum_ || !Home(home_)) return false;
    const bool fresh = file_.empty() || line.size() > maximum_ - bytes_;
    if (fresh && part_ == 999'999) return false;
    auto path = fresh ? home_ / std::format(L"{}-{:06}.jsonl", prefix_, part_ + 1) : file_;
    const HANDLE out = CreateFileW(path.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
        fresh ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (out == INVALID_HANDLE_VALUE) return false;
    DWORD done{};
    BY_HANDLE_FILE_INFORMATION info{};
    bool ok = Ordinary(out, info);
    const auto index = Number(info.nFileIndexHigh, info.nFileIndexLow);
    if (!fresh && (index != index_ || info.dwVolumeSerialNumber != volume_)) ok = false;
    ok = ok && info.nFileSizeLow == (fresh ? 0 : bytes_) &&
         WriteFile(out, line.data(), static_cast<DWORD>(line.size()), &done, nullptr) && done == line.size();
    CloseHandle(out);
    if (!ok) return false;
    if (fresh) {
        file_ = std::move(path);
        ++part_;
        index_ = index;
        volume_ = info.dwVolumeSerialNumber;
        bytes_ = 0;
    }
    if (written) *written = {bytes_, index_, volume_};
    bytes_ += done;
    return true;
}

}  // namespace ds2vr
