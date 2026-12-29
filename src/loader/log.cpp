#include "loader/log.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <utility>

namespace ds2vr {
namespace {

struct File {
    HANDLE value;
    explicit File(HANDLE file) : value(file) {}
    File(const File&) = delete;
    ~File() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    HANDLE Release() { return std::exchange(value, INVALID_HANDLE_VALUE); }
};

std::wstring Slot(const std::wstring& folder, std::size_t index) {
    return folder + (index ? L"\\ds2vr." + std::to_wstring(index) + L".log" : L"\\ds2vr.log");
}

std::wstring StagingFolder(const std::wstring& folder) {
    static std::atomic<unsigned> sequence{};
    return folder + L"\\ds2vr-log-rotation-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
           std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++sequence);
}

class Rotation {
public:
    explicit Rotation(const std::wstring& folder) : stage_(StagingFolder(folder)), next_(stage_ + L"\\next.log") {
        for (std::size_t i = 0; i < slots_.size(); ++i) {
            slots_[i] = Slot(folder, i);
            saved_[i] = Slot(stage_, i);
        }
    }

    ~Rotation() {
        if (!created_) return;
        if (!committed_) {
            while (published_) {
                const auto source = previous_[--published_];
                staged_[source] = MoveFileW(slots_[published_ + 1].c_str(), saved_[source].c_str()) != FALSE;
            }
            DeleteFileW(next_.c_str());
        }
        for (std::size_t i = 0; i < slots_.size(); ++i) {
            if (!staged_[i]) continue;
            if (committed_) DeleteFileW(saved_[i].c_str());
            else MoveFileW(saved_[i].c_str(), slots_[i].c_str());
        }
        // If a path was taken or locked during rollback, keep its original bytes under the staging name.
        RemoveDirectoryW(stage_.c_str());
    }

    bool Prepare() {
        created_ = CreateDirectoryW(stage_.c_str(), nullptr) != FALSE;
        return created_;
    }

    bool Publish() {
        for (std::size_t i = 0; i < slots_.size(); ++i) {
            const auto attributes = GetFileAttributesW(slots_[i].c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                if (GetLastError() == ERROR_FILE_NOT_FOUND) continue;
                return false;
            }
            if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) return false;
            if (!MoveFileW(slots_[i].c_str(), saved_[i].c_str())) return false;
            staged_[i] = true;
        }
        for (std::size_t i = 0; i < slots_.size() && published_ < previous_.size(); ++i) {
            if (!staged_[i]) continue;
            if (!MoveFileW(saved_[i].c_str(), slots_[published_ + 1].c_str())) return false;
            staged_[i] = false;
            previous_[published_++] = i;
        }
        committed_ = MoveFileW(next_.c_str(), slots_[0].c_str()) != FALSE;
        return committed_;
    }

    const std::wstring& next() const { return next_; }
    std::wstring TakeCurrentPath() { return std::move(slots_[0]); }

private:
    const std::wstring stage_, next_;
    std::array<std::wstring, 5> slots_, saved_;
    std::array<bool, 5> staged_{};
    std::array<std::size_t, 4> previous_{};
    std::size_t published_ = 0;
    bool created_ = false, committed_ = false;
};

}  // namespace

std::string FormatLogLine(const LogTime& time, std::string_view message) {
    char stamp[40];
    std::snprintf(stamp, sizeof stamp, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] ", time.year, time.month, time.day,
                  time.hour, time.minute, time.second, time.millisecond);
    std::string line = stamp;
    for (char c : message) line += (c == '\r' || c == '\n') ? ' ' : c;
    line += '\n';
    return line;
}

std::string Utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int count = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), count, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), count, out.data(), size, nullptr, nullptr);
    return out;
}

Log::~Log() {
    if (IsOpen()) CloseHandle(file_);
    if (lease_ != INVALID_HANDLE_VALUE) CloseHandle(lease_);
}

bool Log::Open(const std::wstring& folder) {
    if (IsOpen()) return false;
    CreateDirectoryW(folder.c_str(), nullptr);  // already there is fine; a real failure shows when the file is created
    const auto flags = GetFileAttributesW(folder.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) {
        folder_.clear();
        return false;
    }
    folder_ = folder;
    File lease{CreateFileW((folder + L"\\ds2vr.log.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    BY_HANDLE_FILE_INFORMATION info{};
    if (lease.value == INVALID_HANDLE_VALUE || GetFileType(lease.value) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(lease.value, &info) || info.nNumberOfLinks != 1 ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    Rotation rotation(folder);
    if (!rotation.Prepare()) return false;
    File next{CreateFileW(rotation.next().c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (next.value == INVALID_HANDLE_VALUE || !rotation.Publish()) return false;
    path_ = rotation.TakeCurrentPath();
    file_ = next.Release();
    lease_ = lease.Release();
    return true;
}

void Log::Line(std::string_view message) {
    if (!IsOpen()) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    const std::string line = FormatLogLine({now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                                            now.wMilliseconds}, message);
    std::lock_guard guard(lock_);
    DWORD written = 0;
    WriteFile(file_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

}  // namespace ds2vr
