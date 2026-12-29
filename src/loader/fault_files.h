// The same fault file selection is used for local inspection and for keeping the latest five reports.
#pragma once

#include <windows.h>
#include <dbghelp.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string_view>
#include <vector>

namespace ds2vr::fault_files {
namespace fs = std::filesystem;

inline bool Directory(const fs::path& path) {
    const auto flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) && !(flags & FILE_ATTRIBUTE_REPARSE_POINT);
}

// Keep the directory in place through creation and pruning. Never follow an indirect faults folder.
class Folder {
public:
    explicit Folder(const fs::path& path, bool create = false) {
        if (!path.is_absolute() || !Directory(path.parent_path())) return;
        if (create && !CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return;
        handle_ = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        valid_ = handle_ != INVALID_HANDLE_VALUE && GetFileInformationByHandle(handle_, &info) &&
                 (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    ~Folder() { if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    explicit operator bool() const { return valid_; }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bool valid_ = false;
};

inline bool Named(std::wstring_view name) {
    // The recorder names the pair after the 18 decimal digits of its FILETIME and a nonzero process id.
    return name.size() >= 30 && name.size() <= 39 && name.starts_with(L"fault-") && name.ends_with(L".txt") &&
           name[6] != L'0' && name[24] == L'-' && name[25] != L'0' &&
           name.substr(6, 18).find_first_not_of(L"0123456789") == name.npos &&
           name.substr(25, name.size() - 29).find_first_not_of(L"0123456789") == name.npos;
}

inline bool Discard(HANDLE file) {
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof disposition) != FALSE;
}

// Read and, if requested, delete the same single-link file. Never delete by a path looked up earlier.
inline bool Inspect(const fs::path& path, bool remove, auto accepts) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | (remove ? DELETE : 0), FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) && info.nNumberOfLinks == 1 &&
                    !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                    accepts(file) && (!remove || Discard(file));
    CloseHandle(file);
    return ok;
}

struct Cause {
    DWORD thread{}, code{};

    bool Read(HANDLE file) {
        char prefix[64];
        DWORD count{};
        if (!ReadFile(file, prefix, sizeof prefix, &count, nullptr)) return false;
        std::string_view line(prefix, count);
        const auto end = line.find_first_of("\r\n");
        if (end == line.npos || !line.starts_with("thread ")) return false;
        line = line.substr(7, end - 7);
        constexpr std::string_view marker = " exception 0x";
        const auto split = line.find(marker);
        if (split == line.npos) return false;
        const auto id = std::from_chars(line.data(), line.data() + split, thread);
        const auto value = std::from_chars(line.data() + split + marker.size(), line.data() + line.size(), code, 16);
        return id.ec == std::errc{} && id.ptr == line.data() + split && thread != 0 &&
               value.ec == std::errc{} && value.ptr == line.data() + line.size();
    }

    bool Matches(HANDLE file, bool& failed) const {
        const auto read = [&](std::uint64_t offset, auto& value) {
            LARGE_INTEGER at{};
            at.QuadPart = static_cast<LONGLONG>(offset);
            DWORD got{};
            failed = !SetFilePointerEx(file, at, nullptr, FILE_BEGIN) || !ReadFile(file, &value, sizeof value, &got, nullptr);
            return !failed && got == sizeof value;
        };
        MINIDUMP_HEADER header{};
        if (!read(0, header) || header.Signature != MINIDUMP_SIGNATURE || header.NumberOfStreams > 128) return false;
        for (unsigned i = 0; i < header.NumberOfStreams; ++i) {
            MINIDUMP_DIRECTORY entry{};
            if (!read(header.StreamDirectoryRva + i * sizeof entry, entry)) return false;
            if (entry.StreamType != ExceptionStream) continue;
            MINIDUMP_EXCEPTION_STREAM fault{};
            return entry.Location.DataSize >= sizeof fault && read(entry.Location.Rva, fault) &&
                   fault.ThreadId == thread && fault.ExceptionRecord.ExceptionCode == code;
        }
        return false;
    }
};

// The player stores only this subset, never a whole native CONTEXT or raw stack.
struct Control {
    DWORD64 instruction, stack;
    DWORD flags;
    WORD code_segment, stack_segment;
};

inline bool HasControl(const CONTEXT& saved) {
    return (saved.ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL;
}

inline Control ControlOf(const CONTEXT& saved) {
    return {saved.Rip, saved.Rsp, saved.EFlags, saved.SegCs, saved.SegSs};
}

inline void ToContext(const Control& saved, CONTEXT& out) {
    std::memset(&out, 0, sizeof out);
    out.ContextFlags = CONTEXT_CONTROL;
    out.Rip = saved.instruction;
    out.Rsp = saved.stack;
    out.EFlags = saved.flags;
    out.SegCs = saved.code_segment;
    out.SegSs = saved.stack_segment;
}

inline constexpr std::wstring_view kControlExtension = L".ctx";
inline constexpr std::array<char, 8> kControlFileTag{'D', 'S', '2', 'V', 'R', 'C', 'T', '1'};

struct ControlKey {
    std::uint64_t time;
    DWORD process;
};

inline ControlKey ControlKeyOf(std::wstring_view name) {
    if (!Named(name)) return {};
    const auto number = [](std::wstring_view digits) {
        std::uint64_t value = 0;
        for (const auto digit : digits) value = value * 10 + static_cast<unsigned>(digit - L'0');
        return value;
    };
    const auto process = number(name.substr(25, name.size() - 29));
    if (process > MAXDWORD) return {};
    return {number(name.substr(6, 18)), static_cast<DWORD>(process)};
}

struct ControlFile {
    std::array<char, 8> tag;
    std::uint64_t time;
    DWORD process, thread, exception, reserved;
    Control registers;
};
static_assert(sizeof(ControlFile) == 56);

inline bool WriteControl(HANDLE out, ControlKey key, const Cause& cause, const CONTEXT& saved) {
    if (!HasControl(saved)) return false;
    const ControlFile file{kControlFileTag, key.time, key.process, cause.thread, cause.code, 0, ControlOf(saved)};
    DWORD written{};
    return WriteFile(out, &file, sizeof file, &written, nullptr) && written == sizeof file && FlushFileBuffers(out);
}

inline bool ReadControl(HANDLE in, ControlKey key, const Cause& cause, Control& data, bool& failed) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(in, &size)) {
        failed = true;
        return false;
    }
    ControlFile file{};
    if (size.QuadPart != static_cast<LONGLONG>(sizeof file)) return false;
    DWORD got{};
    if (!ReadFile(in, &file, sizeof file, &got, nullptr) || got != sizeof file) {
        failed = true;
        return false;
    }
    if (!key.time || !key.process || file.tag != kControlFileTag || file.time != key.time ||
        file.process != key.process || file.thread != cause.thread || file.exception != cause.code || file.reserved)
        return false;
    data = file.registers;
    return true;
}

inline std::vector<fs::path> Reports(const fs::path& folder) {
    const Folder held(folder);
    if (!held) return {};
    std::error_code error;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const auto& path = it->path();
        if (Named(path.filename().native()) && Inspect(path, false, [](HANDLE file) { return Cause{}.Read(file); }))
            files.push_back(path);
    }
    if (error) return {};
    std::sort(files.rbegin(), files.rend());
    return files;
}

inline bool PruneAttachment(fs::path path, std::wstring_view extension, auto matches) {
    path.replace_extension(extension);
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool unrelated = false;
    const bool removed = Inspect(path, true, [&](HANDLE file) {
        bool failed = false;
        const bool match = matches(file, failed);
        unrelated = !failed && !match;
        return match;
    });
    return removed || unrelated;
}

inline void Prune(const fs::path& folder) {
    const Folder held(folder);
    if (!held) return;
    auto files = Reports(folder);
    for (std::size_t i = 5; i < files.size(); ++i) {
        Inspect(files[i], true, [&](HANDLE text) {
            Cause cause;
            if (!cause.Read(text)) return false;
            // A locked attachment needs its text as proof of ownership at the next rotation.
            return PruneAttachment(files[i], kControlExtension, [&](HANDLE file, bool& failed) {
                Control control{};
                return ReadControl(file, ControlKeyOf(files[i].filename().native()), cause, control, failed);
            }) && PruneAttachment(files[i], L".dmp", [&](HANDLE file, bool& failed) {
                return cause.Matches(file, failed);
            });
        });
    }
}

}  // namespace ds2vr::fault_files
