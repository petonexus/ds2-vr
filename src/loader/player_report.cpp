#include "loader/player_report.h"
#include "loader/player_history.h"

#include <windows.h>
#include <dbghelp.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

#include "core/json_read.h"
#include "core/stereo_issue.h"
#include "loader/fault_files.h"
#include "loader/report_zip.h"

namespace ds2vr {
namespace {

namespace fs = std::filesystem;

bool RealFolder(const fs::path& folder) {
    const DWORD a = GetFileAttributesW(folder.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

class Source {
public:
    explicit Source(const fs::path& path, DWORD maximum) {
        file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (file_ != INVALID_HANDLE_VALUE && GetFileType(file_) == FILE_TYPE_DISK && GetFileInformationByHandle(file_, &info) &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) && info.nNumberOfLinks == 1 &&
            !info.nFileSizeHigh && info.nFileSizeLow <= maximum) {
            size_ = info.nFileSizeLow;
            index_ = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
            volume_ = info.dwVolumeSerialNumber;
        }
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;
    ~Source() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }

    template <typename T>
    bool Read(std::uint64_t offset, T& value) {
        return ReadAt(offset, &value, static_cast<DWORD>(sizeof value));
    }

    bool ReadLine(std::uint64_t offset, std::string& line) {
        return ReadAt(offset, line.data(), static_cast<DWORD>(line.size()));
    }

    bool IsFile(std::uint64_t volume, std::uint64_t index) const {
        return size_ && volume == volume_ && index == index_;
    }

    explicit operator bool() const { return size_ > 0; }

    // Capture the size once. A writer may keep adding samples during the export.
    void Lines(auto take) {
        if (!size_) return;
        if (!Seek(0)) throw std::runtime_error("cannot rewind report source");
        std::array<char, 32768> data;
        std::string line;
        for (DWORD left = size_; left;) {
            DWORD got = 0;
            if (!ReadFile(file_, data.data(), std::min<DWORD>(left, static_cast<DWORD>(data.size())), &got, nullptr) || !got)
                throw std::runtime_error("cannot read report source");
            left -= got;
            for (DWORD i = 0; i < got; ++i) {
                if (data[i] == '\n') {
                    if (line.size() <= 131072) take(std::string_view(line));
                    line.clear();
                } else if (line.size() <= 131072 && data[i] != '\r') line += data[i];
            }
        }
    }

private:
    bool Seek(std::uint64_t offset) {
        LARGE_INTEGER at{};
        at.QuadPart = static_cast<LONGLONG>(offset);
        return SetFilePointerEx(file_, at, nullptr, FILE_BEGIN) != FALSE;
    }

    bool ReadAt(std::uint64_t offset, void* bytes, DWORD length) {
        if (offset > size_ || length > size_ - offset) return false;
        DWORD got{};
        return Seek(offset) && ReadFile(file_, bytes, length, &got, nullptr) && got == length;
    }

    HANDLE file_;
    DWORD size_ = 0, volume_ = 0;
    std::uint64_t index_ = 0;
};

std::string ExportControl(const fault_files::Control& saved) {
    CONTEXT context;
    fault_files::ToContext(saved, context);
    return {reinterpret_cast<const char*>(&context), sizeof context};
}

// Older installations may have saved a full minidump. Rebuild only the five control fields.
std::string LegacyFaultContext(const fs::path& path, const fault_files::Cause& cause) {
    Source dump(path, 64'000'000);
    MINIDUMP_HEADER header{};
    if (!dump.Read(0, header) || header.Signature != MINIDUMP_SIGNATURE || header.NumberOfStreams > 128) return {};
    for (unsigned i = 0; i < header.NumberOfStreams; ++i) {
        MINIDUMP_DIRECTORY stream{};
        if (!dump.Read(header.StreamDirectoryRva + sizeof stream * i, stream)) return {};
        if (stream.StreamType != ExceptionStream) continue;
        MINIDUMP_EXCEPTION_STREAM exception{};
        CONTEXT saved{};
        if (stream.Location.DataSize < sizeof exception || !dump.Read(stream.Location.Rva, exception) ||
            exception.ThreadId != cause.thread || exception.ExceptionRecord.ExceptionCode != cause.code ||
            exception.ThreadContext.DataSize < sizeof saved || !dump.Read(exception.ThreadContext.Rva, saved) ||
            !fault_files::HasControl(saved)) return {};
        return ExportControl(fault_files::ControlOf(saved));
    }
    return {};
}

std::string FaultContext(fs::path fault) {
    const fault_files::Folder directory(fault.parent_path());
    if (!directory) return {};
    fault_files::Cause cause;
    if (!fault_files::Inspect(fault, false, [&](HANDLE file) { return cause.Read(file); })) return {};
    const auto key = fault_files::ControlKeyOf(fault.filename().native());
    fault.replace_extension(fault_files::kControlExtension);
    if (GetFileAttributesW(fault.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
        return LegacyFaultContext(fault.replace_extension(".dmp"), cause);
    fault_files::Control control{};
    if (!fault_files::Inspect(fault, false, [&](HANDLE file) {
            bool failed = false;
            return fault_files::ReadControl(file, key, cause, control, failed);
        })) return {};
    return ExportControl(control);
}

std::string FaultSummary(const fs::path& file) {
    std::string summary;
    Source(file, 512'000).Lines([&](std::string_view line) {
        if (summary.size() >= 4096) return;
        for (std::string_view key : {"exception 0x", "version.dll+0x", "DS2.exe+0x"}) {
            const auto at = line.find(key);
            if (at == line.npos) continue;
            auto text = line.substr(at + key.size());
            unsigned long code = 0;
            if (std::from_chars(text.data(), text.data() + text.size(), code, 16).ec == std::errc{}) {
                char value[12];
                std::snprintf(value, sizeof value, "%08lx", code);
                summary += std::string(key) + value + "\r\n";
            }
        }
    });
    return summary;
}

using Number = std::uint64_t;
constexpr Number kMarkLimit = 999'999, kTickLimit = 999'999'999'999, kLineLimit = 131072;

bool TakeNumber(std::string_view& text, std::string_view prefix, Number maximum, Number& result) {
    if (!text.starts_with(prefix)) return false;
    text.remove_prefix(prefix.size());
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || result > maximum) return false;
    text.remove_prefix(static_cast<std::size_t>(parsed.ptr - text.data()));
    return true;
}

bool MarkNumbers(std::string_view text, Number& mark, Number& tick) {
    return TakeNumber(text, " ", kMarkLimit, mark) && TakeNumber(text, " at tick ", kTickLimit, tick) && text.empty();
}

struct MarkPart {
    std::wstring name;
    Number volume = 0, file = 0, offset = 0, bytes = 0;
};

struct MarkEvidence {
    Number count = 0, tick = 0;
    std::optional<MarkPart> part;
};

struct SessionEvidence {
    std::wstring name;
    MarkEvidence mark;
};

std::wstring SessionReceipt(std::string_view name) {
    if (name.size() > 48) return {};
    const std::wstring key(name.begin(), name.end());
    return RecordingSession(key + L"-000001.jsonl") == std::wstring_view(key) ? key : std::wstring{};
}

std::optional<MarkPart> PartReceipt(std::string_view text, const MarkEvidence& mark) {
    MarkPart part;
    Number count{}, tick{};
    if (!mark.count || !mark.tick || !TakeNumber(text, "problem recording ", kMarkLimit, count) ||
        !TakeNumber(text, " ", kTickLimit, tick) || count != mark.count || tick != mark.tick ||
        !TakeNumber(text, " ", MAXDWORD, part.volume) ||
        !TakeNumber(text, " ", (std::numeric_limits<Number>::max)(), part.file) || !part.file ||
        !TakeNumber(text, " ", PlayerHistory::limit, part.offset) ||
        !TakeNumber(text, " ", kLineLimit, part.bytes) || !part.bytes || part.bytes > PlayerHistory::limit - part.offset ||
        !text.starts_with(' ') || text.size() > 80) return {};
    text.remove_prefix(1);
    part.name.assign(text.begin(), text.end());
    if (RecordingSession(part.name).empty()) return {};
    return part;
}

bool MarksPart(Source& source, const MarkEvidence& mark) {
    const auto& part = *mark.part;
    if (!source.IsFile(part.volume, part.file)) return false;
    char previous{};
    if (part.offset && (!source.Read(part.offset - 1, previous) || previous != '\n')) return false;
    std::string line(static_cast<std::size_t>(part.bytes), '\0');
    if (!source.ReadLine(part.offset, line) || line.find('\n') != line.size() - 1) return false;
    line.pop_back();
    std::string error;
    const auto sample = core::ReadJson(line, error);
    const auto* count = sample ? sample->Find("mark_number") : nullptr;
    const auto* tick = sample ? sample->Find("mark_tick") : nullptr;
    const auto* event = sample ? sample->Find("incidents") : nullptr;
    return count && count->IsNumber() && count->number == static_cast<double>(mark.count) &&
           tick && tick->IsNumber() && tick->number == static_cast<double>(mark.tick) &&
           event && event->IsArray() && event->items.size() == 1 && event->items.front().IsString() &&
           event->items.front().text == "problem";
}

// Numeric fields have a fixed order. Discard the entire tail if the wording changes or contains unrelated numbers.
std::string Counters(std::string_view key, std::string_view text) {
    Number a{}, b{}, c{};
    if (key == "display Hz" && TakeNumber(text, " ", 250, a) && text.empty()) return " " + std::to_string(a);
    if (key == "tracked controllers" && TakeNumber(text, " ", 2, a) && text.empty()) return " " + std::to_string(a);
    if (key == "problem marked" && MarkNumbers(text, a, b))
        return " " + std::to_string(a) + " at tick " + std::to_string(b);
    if (key == "generated frames: pairs" && TakeNumber(text, " ", 99'999'999, a) && TakeNumber(text, ", made ", 99'999'999, b) &&
        TakeNumber(text, ", plain ", 99'999'999, c) && text.empty())
        return " " + std::to_string(a) + ", made " + std::to_string(b) + ", plain " + std::to_string(c);
    return {};
}

// Rebuild useful events from codes we know. Never attach raw logs, free-form errors or paths.
std::string Events(const fs::path& path, SessionEvidence* session) {
    std::string events;
    bool fsr_stopped = false;
    Source(path, 32'000'000).Lines([&](std::string_view line) {
        if (line.size() < 27 || line.front() != '[' || line.substr(24, 2) != "] ") return;
        const auto stamp = line.substr(0, 26);
        if (stamp.find_first_not_of("0123456789-:. []") != stamp.npos) return;
        line.remove_prefix(26);
        constexpr std::string_view session_prefix = "recording session ", marked_prefix = "problem marked";
        if (session && line.starts_with(session_prefix)) *session = {SessionReceipt(line.substr(session_prefix.size())), {}};
        if (session && line.starts_with(marked_prefix)) {
            session->mark = {};
            MarkEvidence found;
            if (MarkNumbers(line.substr(marked_prefix.size()), found.count, found.tick)) session->mark = found;
        }
        if (session && line.starts_with("problem recording ")) session->mark.part = PartReceipt(line, session->mark);
        if (events.size() > 1'000'000) return;
        if (const auto code = core::FsrStop::Parse(line); !code.empty()) {
            if (!fsr_stopped) events += std::string(stamp) + std::string(core::FsrStop::kPrefix) + std::string(code) + "\r\n";
            fsr_stopped = true;
            return;
        }
        if (line == core::StereoSession::kSharedDlss) {
            if (!fsr_stopped) events += std::string(stamp) + "image issue shared_dlss\r\n";
            return;
        }
        if (line.starts_with("stereo startup ")) {
            const auto event = core::StereoStartup::Event(line);
            if (!fsr_stopped && !event.empty()) events += std::string(stamp) + std::string(event) + "\r\n";
            return;
        }
        if (line == core::StereoIssue::kRecovered || line.starts_with("stereo issue ")) {
            if (fsr_stopped) return;
            if (line == core::StereoIssue::kRecovered) events += std::string(stamp) + std::string(line) + "\r\n";
            else if (const auto issue = core::StereoIssue::Parse(line); !issue.reason.empty())
                events += std::string(stamp) + issue.Line() + "\r\n";
            return;
        }
        for (std::string_view key : {"VR is off", "VR is waiting", "VR is screen", "VR is eyes", "VR is failed",
            "VR: panel opened", "VR: panel closed", "unknown build", "the mod faulted", "VR stays off", "ready:",
            "the second eye could not be prepared", "the mod's frames are on", "VR: a frame generator is loaded",
            "the game's graphics options stay as they are", "problem marked", "display Hz", "tracked controllers", "generated frames: pairs"}) {
            if (!line.starts_with(key)) continue;
            events += stamp;
            events += key;
            events += Counters(key, line.substr(key.size()));
            events += "\r\n";
            break;
        }
    });
    return events;
}

fs::path FileName(const fs::path& destination) {
    static std::atomic<unsigned> sequence = 0;
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t name[100];
    std::swprintf(name, std::size(name), L"DS2-VR-%04u%02u%02u-%02u%02u%02u-%03u-%lu-%u.zip", time.wYear, time.wMonth, time.wDay,
                  time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, GetCurrentProcessId(), ++sequence);
    return destination / name;
}

}  // namespace

fs::path LastPlayerFault(const fs::path& folder) {
    // A valid text report still matters if the game could not write its dump.
    for (const auto& path : fault_files::Reports(folder / "faults"))
        if (Source(path, 512'000)) return path;
    return {};
}

fs::path PlayerReport(const fs::path& folder, const fs::path& destination, const ReportOptions& options) {
    if (folder.empty() || destination.empty() || !RealFolder(folder) || !RealFolder(destination))
        throw std::runtime_error("report folder unavailable");
    const auto path = FileName(destination);
    ReportZip zip(path);
    wchar_t username[512]{};
    DWORD size = static_cast<DWORD>(std::size(username));
    std::string description;
    wchar_t profile[32768]{};
    const auto count = GetEnvironmentVariableW(L"USERPROFILE", profile, static_cast<DWORD>(std::size(profile)));
    if (GetUserNameW(username, &size) && count && count < std::size(profile))
        description = PrivateDescription(options.description, username, fs::path(profile).filename().wstring());
    std::string summary = "DS2 VR  |  Relatório local / Local report\r\n\r\n";
    if (options.description.empty()) summary += "Sem descrição / No description\r\n";
    else if (description.empty()) summary += "Descrição omitida por privacidade / Description omitted for privacy\r\n";
    else {
        summary += description;
        if (description.find("[…]") != description.npos)
            summary += "[…] indica um trecho removido / […] marks removed text\r\n";
    }
    summary += "\r\nLogs disponíveis / Available logs (1 = mais recente / newest)\r\n";
    SessionEvidence evidence;
    for (unsigned i = 0; i < 5; ++i) {
        const auto events = Events(folder / (i ? "ds2vr." + std::to_string(i) + ".log" : "ds2vr.log"), i ? nullptr : &evidence);
        if (!events.empty()) summary += "\r\n[" + std::to_string(i + 1) + "]\r\n" + events;
    }
    if (const auto file = LastPlayerFault(folder); !file.empty()) {
        summary += "\r\nFalha mais recente / Latest fault\r\n" + FaultSummary(file);
        if (options.memory) {
            const auto context = FaultContext(file);
            if (!context.empty()) {
                zip.Add("context-x64.bin", context);
                summary += "Registradores de controle / Control registers (x64 CONTEXT)\r\n";
            }
        }
    }
    auto receipt = options.active_session.empty() ? ReportSession(folder) : std::make_optional(options.active_session);
    if (receipt && receipt->empty()) *receipt = evidence.name;  // logs made before the independent receipt
    const auto session = receipt.value_or(std::wstring{});
    if (!receipt)
        summary += "\r\nSessão não confirmada, gravação omitida / Session unverified, recording omitted\r\n";
    else if (!session.empty() && session != evidence.name)
        summary += "\r\nLog curto da sessão indisponível / No short log for this session\r\n";
    const auto latest = !receipt ? fs::path{} : session.empty() ? folder / "headset.jsonl" : LastRecording(folder, session);
    const auto latest_name = latest.filename().native();
    const auto part_session = RecordingSession(latest_name);
    const auto& mark = evidence.mark;
    const bool mark_from_session = !session.empty() && session == evidence.name;
    std::unique_ptr<Source> samples;
    if (mark_from_session && mark.part && !part_session.empty() && RecordingSession(mark.part->name) == part_session) {
        auto part = std::make_unique<Source>(folder / mark.part->name, static_cast<DWORD>(PlayerHistory::limit));
        if (MarksPart(*part, mark)) samples = std::move(part);
    }
    const bool linked = static_cast<bool>(samples);
    if (!samples && !latest.empty()) samples = std::make_unique<Source>(latest, static_cast<DWORD>(PlayerHistory::limit));
    if (samples && *samples) {
        zip.Begin("headset.jsonl");
        samples->Lines([&](std::string_view line) {
            if (auto clean = PrivateSample(line, options.hands); !clean.empty()) zip.Append(clean);
        });
        zip.End();
        summary += linked ? "\r\nParte da última marca desta gravação / Recording part containing the last mark (headset.jsonl)\r\n" :
                            "\r\nArquivo mais recente / Latest recording part (headset.jsonl)\r\n";
        if (options.hands) summary += "Inclui as posições das mãos disponíveis / Includes available hand positions\r\n";
    }
    if (mark_from_session && mark.count && !linked)
        summary += "A última marca da sessão mais recente não tem gravação comprovadamente vinculada / "
                   "No verified recording for the last mark of the latest session\r\n";
    zip.Add("relatorio.txt", "\xef\xbb\xbf" + summary);
    zip.Finish();
    return path;
}

}  // namespace ds2vr
