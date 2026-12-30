#include "loader/player_record.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <fstream>
#include <thread>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/json_read.h"
#include "core/pair_pace.h"
#include "ds2/issues.h"
#include "loader/host.h"
#include "loader/player_fields.h"
#include "loader/player_report.h"
#include "loader/sha256.h"

namespace ds2vr {
namespace {

using Result = ds2::Issues::Result;
using Mode = ds2::Issues::Mode;

std::string ThisModule() noexcept try {
    HMODULE self{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ThisModule), &self)) {
        std::vector<wchar_t> name(32768);
        const auto size = GetModuleFileNameW(self, name.data(), static_cast<DWORD>(name.size()));
        std::string hex;
        DWORD error{};
        if (size && size < name.size() && Sha256Hex(name.data(), hex, error)) return core::JsonText(hex);
    }
    return "null";
} catch (...) { return "null"; }

std::string BridgeRates(const std::filesystem::path& home) noexcept try {
    // An external layer can report rates for other programs. Only consume a recent,
    // matching record from the tray's normal directory next to this player's home.
    if (!GetModuleHandleW(L"XR_APILAYER_XRFrameBridge_diagnostic.dll") || !home.is_absolute()) return "null";
    const auto folder = home.parent_path() / "ofxr-bridge";
    const auto directory = GetFileAttributesW(folder.c_str());
    if (directory == INVALID_FILE_ATTRIBUTES || !(directory & FILE_ATTRIBUTE_DIRECTORY) || (directory & FILE_ATTRIBUTE_REPARSE_POINT))
        return "null";
    const auto path = folder / "status.json";
    const auto attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) return "null";
    const auto age = std::filesystem::file_time_type::clock::now() - std::filesystem::last_write_time(path);
    if (age < -std::chrono::seconds(1) || age > std::chrono::seconds(10)) return "null";
    std::ifstream stream(path, std::ios::binary);
    std::string json(65536, '\0');
    stream.read(json.data(), static_cast<std::streamsize>(json.size()));
    if (!stream.eof() || stream.bad()) return "null";
    json.resize(static_cast<std::size_t>(stream.gcount()));
    return RecordedRates(json, GetCurrentProcessId());
} catch (...) { return "null"; }

void Save(std::filesystem::path folder, std::wstring session) noexcept {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    auto& issues = ds2::PlayerIssues();
    try {
        PlayerReport(folder, folder, {"", false, false, std::move(session)});
        issues.report = Result::Saved;
    } catch (...) {
        issues.report = Result::Failed;
    }
    ++issues.version;
}

}  // namespace

PlayerRecord::PlayerRecord(Host& host) : host_(host), folder_(host.folder()), history_(folder_) {
    if (!history_.BeginSession()) host_.log().Line("report session receipt unavailable");
    host_.log().Line("recording session " + Utf8(history_.Session()));
    bool failed{};
    const auto mode = RecordMode(folder_, true, &failed);
    if (failed)
        host_.log().Line("recording preference unreadable or already claimed; check the next session in the launcher");
    persistent_ = mode == 2;
    ds2::PlayerIssues().ReadRecording(mode, failed);
}

void PlayerRecord::Display(const std::string& status) {
    if (folder_.empty()) return;
    std::string error;
    const auto root = core::ReadJson(status, error);
    const auto* state = root ? root->Find("state") : nullptr;
    if (state && state->text == "eyes") {
        std::string pair;
        if (host_.Ask("view pair", pair)) {
            const auto measured = MeasuredStatus(status, pair, false);
            const auto input = core::JsonString(measured, "measure_input");
            if (!input.empty() && input != source_) {
                host_.log().Line(input);
                source_ = input;
            }
            const auto line = core::JsonString(measured, "measure_eye_resolution");
            if (!line.empty() && line != resolution_) {
                host_.log().Line(line);
                resolution_ = line;
            }
        }
    }
    const auto* p = root ? root->Find("display_period_ns") : nullptr;
    const auto hz = p && p->IsNumber() && p->number > 0 && p->number < 1e9
        ? core::HeadsetHz(static_cast<std::int64_t>(p->number)) : 0u;
    // Older status samples supply only a period and controller count. A reported
    // inactive state takes precedence over any period left over from the headset.
    if ((state && state->text != "eyes" && state->text != "screen") || !hz) {
        // Clear the live reading once. Reconnecting at the same rate must emit a fresh sample.
        if (std::exchange(hz_, 0u)) host_.log().Line("display Hz 0");
        return;
    }
    if (const auto* hands = root->Find("tracked_controllers"); hands && hands->IsNumber() && hands->number >= 0 &&
        hands->number <= 2 && hands->number == std::trunc(hands->number)) {
        const int seen = static_cast<int>(hands->number);
        if (seen != controllers_) {
            controllers_ = seen;
            host_.log().Line("tracked controllers " + std::to_string(seen));
        }
    }
    if (hz == hz_) return;
    hz_ = hz;
    host_.log().Line("display Hz " + std::to_string(hz));
}

void PlayerRecord::Sample(unsigned mark, std::uint64_t mark_tick) {
    std::string status;
    if (!host_.Ask("vr status", status) || status.size() < 3 || status.front() != '{' || status.back() != '}') return;
    const auto now = host_.Now();
    const auto seconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    // Same top-level fields as Wearing.observe. No private paths or lab scenes.
    if (module_hash_.empty()) module_hash_ = ThisModule();
    core::Json sample;
    sample.Raw("at", std::to_string(seconds)).Add("version", now.version).Add("faults", now.faults)
        .Raw("card", RecordedCard(status)).Raw("ofxr", BridgeRates(folder_)).Raw("start_scene", "null").Add("checkout", "player")
        .Raw("requested_dll_sha256", module_hash_).Raw("incidents", mark ? R"(["problem"])" : "[]");
    if (mark) sample.Add("mark_number", mark).Add("mark_tick", mark_tick);
    auto line = sample.Text();
    line.pop_back();
    line += ", " + status.substr(1) + "\n";
    RecordingLine written;
    if (!history_.Append(line, mark ? &written : nullptr)) {
        ds2::PlayerIssues().Failed(persistent_);
        return;
    }
    if (mark) {
        // The short log keeps a local receipt only after the complete marked line was written.
        host_.log().Line("problem recording " + std::to_string(mark) + " " + std::to_string(mark_tick) + " " +
                         std::to_string(written.volume) + " " + std::to_string(written.file_index) + " " +
                         std::to_string(written.offset) + " " + std::to_string(line.size()) + " " +
                         Utf8(history_.Current().filename().native()));
    }
}

void PlayerRecord::Tend() noexcept try {
    auto& issues = ds2::PlayerIssues();
    if (folder_.empty()) {
        if (issues.record == Mode::Stopping) issues.Failed(false);
        if (ds2::Issues::Pending(issues.report.load())) {
            issues.report = Result::Failed;
            ++issues.version;
        }
        return;
    }
    const auto now = GetTickCount64();
    const auto count = issues.count.load();
    const bool mark = count != marks_;
    const auto mark_tick = mark ? issues.marked.load() : 0;
    if (mark) {
        host_.log().Line("problem marked " + std::to_string(count) + " at tick " + std::to_string(mark_tick));
        marks_ = count;
    }
    const auto mode = issues.ApplyRecording(persistent_, [&](unsigned setting) { return SetRecordMode(folder_, setting); });
    if ((mode == Mode::Session || mode == Mode::Always) && (mark || now >= next_)) {
        Sample(mark ? count : 0, mark_tick);
        next_ = now + 2000;
    }
    if (issues.StartReport(marks_)) {
        try {
            std::thread(Save, folder_, history_.Session()).detach();  // the player's host is pinned for the life of the process
        } catch (...) {
            issues.report = Result::Failed;
            ++issues.version;
        }
    }
} catch (...) {
    ds2::PlayerIssues().Failed(persistent_);
}

}  // namespace ds2vr
