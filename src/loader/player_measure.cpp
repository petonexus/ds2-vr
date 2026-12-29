#include "loader/player_measure.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>

#include "core/json.h"
#include "core/json_read.h"
#include "core/measure_scale.h"
#include "core/pair_pace.h"
#include "decima/fsr_choice.h"

namespace ds2vr {
namespace {

namespace fs = std::filesystem;
constexpr auto kRequest = "player-measure-request.txt", kActive = "player-measure-active.txt", kResult = "player-measure-result.json";
constexpr auto kPage = "player-measure-page.txt";
constexpr std::uint64_t kPageMs = 15'000;  // three missed five-second signals, independent of the server's lifetime
constexpr std::uint64_t kPollMs = 500, kWarmMs = 30'000, kVisitMs = 35'000, kSettleMs = 10'000, kWaitingMs = 120'000;
constexpr std::array<unsigned, 4> kScales{80, 100, 100, 80};
constexpr unsigned kMinimum = 32;  // of the 50 possible half-second readings after settling
constexpr double kMemoryRoomMb = 700;

struct Handle {
    HANDLE value;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

std::uint64_t Creation(HANDLE process) {
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(process, &creation, &exit, &kernel, &user)) return 0;
    return (std::uint64_t{creation.dwHighDateTime} << 32) | creation.dwLowDateTime;
}

std::string Read(const fs::path& path) {
    const Handle read{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    BY_HANDLE_FILE_INFORMATION info{};
    char data[4096];
    DWORD size = 0;
    if (read.value == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(read.value, &info) || info.nNumberOfLinks != 1 ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
        info.nFileSizeLow >= sizeof data || !ReadFile(read.value, data, sizeof data, &size, nullptr) || size != info.nFileSizeLow) return {};
    return {data, size};
}

bool Write(const fs::path& path, std::string_view text) {
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    const auto temporary = path.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".next";
    const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    const bool saved = text.size() < 4096 && WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                       written == text.size();
    CloseHandle(file);
    if (saved && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}

std::string Ticket(std::uint64_t issued) {
    const auto born = Creation(GetCurrentProcess());
    if (!born) return {};
    return std::to_string(GetCurrentProcessId()) + " " + std::to_string(born) + " " + std::to_string(issued);
}

struct Request {
    DWORD pid = 0;
    std::uint64_t born = 0, issued = 0;
};

bool Waiting(std::uint64_t issued, std::uint64_t now) {
    return issued <= now && now - issued < kWaitingMs;
}

bool DecodeTicket(const std::string& ticket, Request& request) {
    std::istringstream values(ticket);
    return (values >> request.pid >> request.born >> request.issued) && values.eof() && request.pid && request.born;
}

bool Pending(const std::string& ticket, std::uint64_t now, Request& request) {
    return DecodeTicket(ticket, request) && Waiting(request.issued, now);
}

// A local, session-scoped event lives with this game host even when the game exits without
// saving a final report. No game path, account, PID or event name goes into the status.
std::wstring PresenceName(const Request& request) {
    return L"Local\\DS2VR.PlayerMeasure." + std::to_wstring(request.born) + L"." + std::to_wstring(request.issued);
}

bool HostHere(const std::string& ticket, std::uint64_t now) {
    Request request;
    if (!DecodeTicket(ticket, request) || request.issued > now) return false;
    const Handle host{OpenEventW(SYNCHRONIZE, FALSE, PresenceName(request).c_str())};
    return host.value && WaitForSingleObject(host.value, 0) == WAIT_OBJECT_0;
}

bool PageHere(const fs::path& home, const std::string& ticket, std::uint64_t now) {
    const auto page = Read(home / kPage);
    if (!page.starts_with(ticket + " ")) return false;
    std::istringstream signal(page.substr(ticket.size() + 1));
    std::uint64_t at = 0;
    // A signal may have arrived since the host read the clock at the start of its poll.
    return (signal >> at) && signal.eof() && (at <= now ? now - at < kPageMs : at - now <= kPollMs);
}

bool Flag(const core::JsonValue& obj, const char* key, bool value = true) {
    const auto* flag = obj.Find(key);
    return flag && flag->IsBool() && flag->yes == value;
}

double Number(const core::JsonValue& obj, const char* key, double low, double high, double otherwise = 0) {
    const auto* field = obj.Find(key);
    return field && field->IsNumber() && field->number >= low && field->number <= high ? field->number : otherwise;
}

double Part(std::vector<double> values, double fraction) {
    if (values.empty()) return 0;
    const auto index = static_cast<std::size_t>(static_cast<double>(values.size() - 1) * fraction);
    std::ranges::nth_element(values, values.begin() + index);
    return values[index];
}

bool Similar(double first, double second, double minimum, double share) {
    return std::abs(first - second) <= std::max(minimum, share * std::max(first, second));
}

// Keep this ticket in place just while committing a result or a temporary scale. Never hold
// the handle across a VR query. If the launcher already retired it, a late sample has no effect.
bool WhileActive(const fs::path& home, const std::string& ticket, auto commit) {
    const auto path = home / kActive;
    const Handle guard{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    return guard.value != INVALID_HANDLE_VALUE && !ticket.empty() && Read(path) == ticket && commit();
}

// Under the launcher's action lock, the only transition between these two checks is a host
// claiming the same request. Do not report a cancellation if the marker is still in use.
bool Retire(const fs::path& home, const std::string& ticket, std::string_view reason = "cancelled") {
    if (ticket.empty()) return false;
    const bool queued = Read(home / kRequest) == ticket && DeleteFileW((home / kRequest).c_str());
    if (!queued && (Read(home / kActive) != ticket || !DeleteFileW((home / kActive).c_str()))) return false;
    std::string error;
    const auto previous = core::ReadJson(Read(home / kResult), error);
    const auto seconds = !queued && previous ? static_cast<unsigned>(Number(*previous, "seconds", 0, 170)) : 0;
    const auto stopped = core::Json().Add("phase", "stopped").Add("why", reason).Add("seconds", seconds).Text();
    if (!Write(home / kResult, stopped)) {
        Write(home / kPage, "write-error");
        return false;
    }
    DeleteFileW((home / kPage).c_str());
    return true;
}

}  // namespace

bool RequestPlayerMeasure(const fs::path& home, std::uint64_t now) {
    if (home.empty()) return false;
    const auto ticket = Ticket(now);
    if (ticket.empty()) return false;
    CancelPlayerMeasure(home);
    if (GetFileAttributesW((home / kActive).c_str()) != INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW((home / kRequest).c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    if (!Write(home / kPage, ticket + " " + std::to_string(now))) return false;
    // Confirm this opening can publish progress before launching, and retire any previous suggestion.
    if (Write(home / kResult, R"({"phase": "waiting"})") && Write(home / kRequest, ticket)) return true;
    DeleteFileW((home / kPage).c_str());
    return false;
}

bool UpdatePlayerMeasure(const fs::path& home, std::uint64_t issued, std::uint64_t now, bool cancel) {
    if (home.empty()) return false;
    const auto ticket = Ticket(issued);
    const bool queued = !ticket.empty() && Read(home / kRequest) == ticket;
    if (ticket.empty() || (!queued && (Read(home / kActive) != ticket || !HostHere(ticket, now)))) return false;
    if (cancel) return Retire(home, ticket);
    if (queued && !Waiting(issued, now)) return false;
    return PageHere(home, ticket, now) && Write(home / kPage, ticket + " " + std::to_string(now));
}

void EndQueuedPlayerMeasure(const fs::path& home, std::uint64_t issued) {
    const auto ticket = Ticket(issued);
    if (!home.empty() && !ticket.empty() && Read(home / kRequest) == ticket && !Retire(home, ticket, "game-closed"))
        DeleteFileW((home / kPage).c_str());
}

void CancelPlayerMeasure(const fs::path& home) noexcept try {
    if (home.empty()) return;
    const auto request = Read(home / kRequest);
    // A normal launch also withdraws the page's signal if cleanup is blocked.
    if (!Retire(home, request.empty() ? Read(home / kActive) : request)) DeleteFileW((home / kPage).c_str());
} catch (...) {}

std::string PlayerMeasureStatus(const fs::path& home, bool running, bool opening, std::uint64_t now) {
    if (home.empty()) return R"({"phase":"idle"})";
    if (const auto ticket = Read(home / kRequest); !ticket.empty()) {
        // A late process can be present long after the window for accepting the opt-in has passed.
        Request request;
        if (!Pending(ticket, now, request)) return R"({"phase":"stopped","why":"launch-timeout"})";
        if (!PageHere(home, ticket, now)) return R"({"phase":"stopped","why":"page-closed"})";
        return running || opening ? R"({"phase":"queued"})" : R"({"phase":"stopped","why":"game-closed"})";
    }
    if (Read(home / kPage) == "write-error") return R"({"phase":"stopped","why":"write-error"})";
    const auto result = Read(home / kResult);
    std::string error;
    const auto parsed = core::ReadJson(result, error);
    const auto phase = core::JsonString(result, "phase");
    if (!parsed || !parsed->IsObject() || phase.empty()) return R"({"phase":"idle"})";
    if (phase == "waiting" || phase == "warming" || phase == "measuring") {
        if (!running) return R"({"phase":"stopped","why":"game-closed"})";
        const auto ticket = Read(home / kActive);
        if (ticket.empty()) return R"({"phase":"stopped","why":"cancelled"})";
        if (!HostHere(ticket, now)) return R"({"phase":"stopped","why":"game-closed"})";
        if (!PageHere(home, ticket, now)) return R"({"phase":"stopped","why":"page-closed"})";
    }
    return result;
}

PlayerMeasure::PlayerMeasure(fs::path home) : home_(std::move(home)) {}

PlayerMeasure::~PlayerMeasure() {
    if (presence_) CloseHandle(presence_);
    if (launcher_) {
        core::SetMeasureEyeScale(0, 0);
        CloseHandle(launcher_);
    }
}

bool PlayerMeasure::Claim(std::uint64_t now) {
    if (home_.empty()) return false;
    auto text = Read(home_ / kRequest);
    Request request;
    DWORD launcher_session = 0, game_session = 0;
    if (!Pending(text, now, request) || !PageHere(home_, text, now) ||
        !ProcessIdToSessionId(request.pid, &launcher_session) || !ProcessIdToSessionId(GetCurrentProcessId(), &game_session) ||
        launcher_session != game_session) return false;
    Handle process{OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, request.pid)};
    if (!process.value || Creation(process.value) != request.born || WaitForSingleObject(process.value, 0) != WAIT_TIMEOUT)
        return false;
    const auto name = PresenceName(request);
    SetLastError(ERROR_SUCCESS);
    Handle presence{CreateEventW(nullptr, TRUE, TRUE, name.c_str())};
    if (!presence.value || GetLastError() == ERROR_ALREADY_EXISTS ||
        !MoveFileExW((home_ / kRequest).c_str(), (home_ / kActive).c_str(), 0) || Read(home_ / kActive) != text) return false;
    ticket_ = std::move(text);
    issued_ = request.issued;
    launcher_ = std::exchange(process.value, nullptr);
    presence_ = std::exchange(presence.value, nullptr);
    until_ = now + kWaitingMs;
    if (!Publish("waiting")) {
        Stop("stopped", "write-error");
        return false;
    }
    return true;
}

bool PlayerMeasure::Wants(std::uint64_t now) noexcept try {
    if (now < next_) return false;
    next_ = now + kPollMs;
    if (!std::exchange(tried_, true) && !Claim(now)) return false;
    if (!launcher_) return false;
    if (Read(home_ / kActive) != ticket_ || WaitForSingleObject(launcher_, 0) != WAIT_TIMEOUT) {
        Stop("stopped", "cancelled");
        return false;
    }
    if (!PageHere(home_, ticket_, now)) {
        Stop("stopped", "page-closed");
        return false;
    }
    if (!began_ && now >= until_) {
        Stop("stopped", "waiting-timeout");
        return false;
    }
    return true;
} catch (...) {
    core::SetMeasureEyeScale(0, 0);
    try { Stop("stopped", "measurement-error"); } catch (...) {}
    return false;
}

bool PlayerMeasure::Publish(std::string_view phase, unsigned seconds, std::string_view why, std::string_view result) {
    const bool measuring = phase == "measuring" && visit_ < kScales.size();
    const auto text = core::Json().Add("phase", phase).Add("seconds", seconds).Add("why", why)
        .Add("visit", measuring ? visit_ + 1 : 0).Add("scale", measuring ? kScales[visit_] : 0)
        .Add("simulator", simulator_).Raw("result", result).Text();
    return WhileActive(home_, ticket_, [&] { return Write(home_ / kResult, text); });
}

void PlayerMeasure::Stop(std::string_view phase, std::string_view why, std::string_view result) {
    core::SetMeasureEyeScale(0, 0);
    if (launcher_) CloseHandle(std::exchange(launcher_, nullptr));
    const auto duration = static_cast<unsigned>((kWarmMs + kScales.size() * kVisitMs) / 1000);
    const bool saved = Publish(phase, phase == "complete" ? duration : elapsed_, why, result);
    if (!ticket_.empty() && Read(home_ / kActive) == ticket_) {
        if (saved) DeleteFileW((home_ / kPage).c_str());
        else Write(home_ / kPage, "write-error");  // the result itself may be locked
        DeleteFileW((home_ / kActive).c_str());
    }
    if (presence_) CloseHandle(std::exchange(presence_, nullptr));
}

PlayerMeasure::Sample PlayerMeasure::ReadSample(std::string_view status) {
    Sample sample;
    std::string error;
    const auto root = core::ReadJson(status, error);
    if (!root || !root->IsObject()) return sample;
    const auto num = [&](const char* key, double low, double high) { return Number(*root, key, low, high); };
    sample.frame_tick = static_cast<std::uint64_t>(num("sample_tick_ms", 1, 1e15));
    sample.unique = static_cast<std::uint64_t>(num("stereo_unique", 1, 1e15));
    // The saved starting scale can be lower than either temporary calibration pass.
    sample.setting.scale = static_cast<unsigned>(std::lround(num("render_scale_percent", 50, 100)));
    sample.setting.eye_width = static_cast<unsigned>(num("eye_width", 1, 20'000));
    sample.setting.eye_height = static_cast<unsigned>(num("eye_height", 1, 20'000));
    const auto period = static_cast<std::int64_t>(num("display_period_ns", 6'600'000, 14'300'000));
    sample.setting.hz = core::HeadsetHz(period);
    sample.setting.mode = Flag(*root, "frame_generation") ? 2 : Flag(*root, "own_frames") && Flag(*root, "frame_generation", false) ? 1 : 0;
    const auto hz = sample.setting.hz;
    const auto normal = hz ? static_cast<unsigned>(std::lround(static_cast<double>(hz) / std::max(2l, std::lround(hz / 30.0)))) : 0;
    const auto paced = num("pair_limit_hz", 1, 144);
    sample.setting.target = sample.setting.mode == 1 ? (hz == 72 && paced == 24 ? 24 : normal) : 0;
    if (sample.setting.mode == 1 && hz == 80) {
        // Twenty measured pairs can also mean a missed 3x target. Confirm the live
        // camera limit against the active session before accepting either pace.
        const auto expected = core::RefreshesPerPair(period) == 4 ? 20u : 27u;
        if (paced != expected) return sample;
        sample.setting.target = expected;
    }
    sample.setting.picture = core::JsonString(status, "picture_form");
    sample.setting.one_eye = Flag(*root, "one_eye");
    // These counters advance at submission, including pairs between two launcher samples.
    const bool single = sample.setting.picture == "one_eye";
    const auto views = num("views_sent", 1, 2);
    const auto matched = num(single ? "one_eye_single" : "two_view_pairs", 1, 1e15);
    const auto other = Number(*root, single ? "two_view_pairs" : "one_eye_single", 0, 1e15, -1);
    if ((single || sample.setting.picture == "sharp" || sample.setting.picture == "whole") &&
        Flag(*root, "one_eye", single) && views == (single ? 1 : 2) && matched == std::trunc(matched) &&
        other >= 0 && other == std::trunc(other)) {
        sample.matched = static_cast<std::uint64_t>(matched);
        sample.other = static_cast<std::uint64_t>(other);
    }
    // A cold memory reading and the larger texture of One eye also have a picture_whole report.
    if (const auto* whole = root->Find("picture_whole"); whole && whole->IsObject() && sample.setting.picture == "whole")
        sample.whole_refused = Flag(*whole, "asked") && Flag(*whole, "on", false) && Flag(*whole, "refused");
    sample.effective = static_cast<unsigned>(std::lround(num("eye_percent", 78, 102)));
    sample.width = static_cast<unsigned>(num("measure_drawn_width", 1, 32'768));
    sample.height = static_cast<unsigned>(num("measure_drawn_height", 1, 32'768));
    sample.rate = Number(*root, "pairs_per_second", 0, 300, -1);
    sample.ready = Flag(*root, "ok") && Flag(*root, "first_person") && Flag(*root, "panel", false) &&
                   Flag(*root, "measure_menu_clear") && core::JsonString(status, "state") == "eyes" && hz &&
                   sample.frame_tick && sample.setting.eye_width && sample.setting.eye_height && sample.setting.scale &&
                   !sample.setting.picture.empty() && sample.width && sample.height && sample.rate >= 0;
    if (const auto* memory = root->Find("game_memory"); memory && Number(*memory, "samples", 1, 1e12) &&
        Number(*memory, "age_ms", 0, 3000, -1) >= 0) {
        const auto budget = Number(*memory, "budget_mb", 1, 1e6), used = Number(*memory, "used_mb", 0, 1e6, -1);
        if (budget > 0 && used >= 0) sample.free_mb = std::max(0.0, budget - used);
    }
    if (const auto* load = root->Find("pair_load")) {
        if (const auto* pairs = load->Find("last_pairs"); pairs && pairs->IsArray()) {
            std::vector<double> recent;
            for (const auto& row : pairs->items) {
                if (row.items.size() >= 3 && row.items[2].IsNumber() && row.items[2].number > 0 && row.items[2].number <= 1e6)
                    recent.push_back(row.items[2].number / 1000);
            }
            if (recent.size() >= 4) sample.camera_ms = Part(std::move(recent), .9);
        }
    }
    return sample;
}

void PlayerMeasure::Observe(std::uint64_t now, std::string_view status, int faults, bool simulator) noexcept try {
    if (!launcher_) return;
    simulator_ = simulator_ || simulator;
    if (faults) return Stop("stopped", "game-fault");
    // On a hybrid PC the game can select another adapter after the launcher has armed the measurement.
    if (decima::fsr::selection.route() == decima::fsr::Route::Radeon) return Stop("stopped", "measure-mode");
    if (began_ && (now < last_observed_ || now - last_observed_ >= core::kMeasureScaleMs)) return Stop("stopped", "sample-gap");
    last_observed_ = now;
    const auto sample = ReadSample(status);
    if (sample.ready && sample.setting.mode != 1) return Stop("stopped", "measure-mode");
    if (began_ && sample.ready && sample.whole_refused) return Stop("stopped", "whole-refused");
    // The report's tick is the time of the query. A new projection needs a fresh picture id as well.
    if (began_ && sample.ready && sample.unique <= last_unique_) return Stop("stopped", "sample-gap");
    const bool fresh = sample.ready && sample.unique > last_unique_ && sample.frame_tick > last_frame_ && sample.frame_tick <= now + kPollMs &&
                       now <= sample.frame_tick + core::kMeasureScaleMs;
    last_frame_ = sample.frame_tick;
    last_unique_ = sample.unique;
    const bool submitted = sample.matched > last_matched_;
    const bool switched = sample.other != last_other_;
    last_matched_ = sample.matched;
    last_other_ = sample.other;
    if (!began_) {
        if (!fresh || !submitted || sample.whole_refused || (settings_ && *settings_ != sample.setting)) {
            elapsed_ = static_cast<unsigned>((now - (until_ - kWaitingMs)) / 1000);
            if (warm_ || now >= told_ + 2000) {
                told_ = now;
                if (!Publish("waiting", elapsed_)) return Stop("stopped", "write-error");
            }
            settings_.reset();
            warm_ = 0;
            return;
        }
        if (!warm_) {
            warm_ = now;
            settings_ = sample.setting;
        }
        if (now - warm_ >= kWarmMs) began_ = now;
    }
    if (began_) {
        if (!fresh || *settings_ != sample.setting) return Stop("stopped", "view-changed");
        const auto elapsed = now - began_;
        // Ignore earlier submissions during the texture change. Every measured interval must keep the requested view count.
        if (!submitted || (elapsed > kSettleMs && switched)) return Stop("stopped", "view-count");
        auto& visit = visits_[visit_];
        if (elapsed >= kSettleMs) {
            if (sample.effective != kScales[visit_] || (visit.width &&
                (sample.width != visit.width || sample.height != visit.height))) return Stop("stopped", "scale-unconfirmed");
            visit.width = sample.width;
            visit.height = sample.height;
            visit.rates.push_back(sample.rate);
            if (sample.camera_ms) visit.camera_times.push_back(*sample.camera_ms);
            if (sample.free_mb) {
                visit.free_mb = std::min(visit.free_mb.value_or(*sample.free_mb), *sample.free_mb);
                ++visit.memory_samples;
            }
        }
        if (elapsed >= kVisitMs) {
            if (visit.rates.size() < kMinimum) return Stop("stopped", "too-few-samples");
            if (++visit_ == visits_.size()) return Stop("complete", {}, Summarize());
            began_ = now;
        }
        if (!WhileActive(home_, ticket_, [&] {
                core::SetMeasureEyeScale(now, kScales[visit_]);
                return true;
            })) return Stop("stopped", "cancelled");
    }
    const auto elapsed = began_ ? kWarmMs + visit_ * kVisitMs + now - began_ : now - warm_;
    elapsed_ = static_cast<unsigned>(elapsed / 1000);
    if (now >= told_ + 2000) {
        told_ = now;
        if (!Publish(began_ ? "measuring" : "warming", elapsed_)) Stop("stopped", "write-error");
    }
} catch (...) {
    core::SetMeasureEyeScale(0, 0);
    try { Stop("stopped", "measurement-error"); } catch (...) {}
}

std::string PlayerMeasure::Summarize() const {
    const auto& [a, b, c, d] = visits_;
    const auto low_a = Part(a.rates, .1), high_b = Part(b.rates, .1), high_c = Part(c.rates, .1), low_d = Part(d.rates, .1);
    const auto low = std::min(low_a, low_d), high = std::min(high_b, high_c);
    const bool comparable = a.width == d.width && a.height == d.height && b.width == c.width && b.height == c.height &&
                            a.width < b.width && a.height < b.height && Similar(low_a, low_d, 2.5, .12) && Similar(high_b, high_c, 2.5, .12);
    const auto safe = [](const Visit& visit, double target) {
        return target > 0 && Part(visit.rates, .1) >= .95 * target && visit.memory_samples >= kMinimum &&
               visit.free_mb.value_or(0) >= kMemoryRoomMb && visit.camera_times.size() >= kMinimum &&
               Part(visit.camera_times, .9) <= .92 * 1000 / target;
    };
    unsigned scale = 0;
    bool triple = false;
    if (comparable && !simulator_ && settings_->target) {
        const auto target = settings_->target;
        if (safe(b, target) && safe(c, target)) scale = 100;
        else if (safe(a, target) && safe(d, target)) scale = 80;
        else if (settings_->mode == 1 && settings_->hz == 72 && target == 36 && low < .95 * target && safe(a, 24) && safe(d, 24)) {
            scale = 80;
            triple = true;
        }
    }
    return core::Json().Add("issued", std::to_string(issued_)).Add("picture", settings_->picture)
        .Add("base_scale", settings_->scale).Add("comparable", comparable).Add("hz", settings_->hz)
        .Add("low_pairs", low).Add("high_pairs", high).Add("scale", scale).Add("triple72", triple).Text();
}

}  // namespace ds2vr
