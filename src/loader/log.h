#pragma once
// ds2vr.log: UTF-8, one line at a time, the current session and four previous ones.
#include <windows.h>

#include <mutex>
#include <string>
#include <string_view>

namespace ds2vr {

struct LogTime {
    unsigned year, month, day, hour, minute, second, millisecond;
};

// "[2026-12-16 10:11:12.345] message\n". Line breaks inside the message become spaces: one message, one line.
std::string FormatLogLine(const LogTime& time, std::string_view message);

std::string Utf8(std::wstring_view text);

class Log {
public:
    Log() = default;
    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;
    ~Log();

    // Opens the current session log and keeps up to four earlier ones. A valid folder remains available for
    // settings and recording even if the short session log could not be opened.
    bool Open(const std::wstring& folder);
    bool IsOpen() const { return file_ != INVALID_HANDLE_VALUE; }
    const std::wstring& folder() const { return folder_; }
    const std::wstring& path() const { return path_; }

    // One WriteFile call per line, so a crash loses nothing that was said and two threads never mix lines.
    void Line(std::string_view message);

private:
    std::mutex lock_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE lease_ = INVALID_HANDLE_VALUE;
    std::wstring folder_;
    std::wstring path_;
};

}  // namespace ds2vr
