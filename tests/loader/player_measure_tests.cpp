// The native measurement uses only a private fixture and a made-up compositor status.
#include "loader/player_measure.h"

#include <windows.h>

#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

#include "common.h"
#include "core/json.h"
#include "core/json_read.h"
#include "core/measure_scale.h"
#include "core/pair_pace.h"
#include "decima/fsr_choice.h"
#include "loader/player_fields.h"

namespace {
namespace fs = std::filesystem;
using loadertest::Require;

constexpr char kFit[] = "the player's file must not be changed";

struct Bench {
    fs::path folder;
    std::uint64_t now = 1'000;
    std::vector<unsigned> scales;
    unsigned hz = 90, base = 90;
    int limit = -1;
    int faults = 0;
    bool menu = false, panel = false, simulator = false, one_eye = false, support = true, wrong_scale = false;
    bool changing_scene = false, own = true, external = false, frozen = false;
    bool whole = false, single_unavailable = false;  // picture_form remains the player's choice during fallback
    bool wrong_views = false, no_views = false, frozen_views = false;
    std::uint64_t singles = 0, doubles = 0;
    std::string whole_status;
    std::uint64_t projected = 0;
    bool page = true;
    std::string ticket;
    ds2vr::PlayerMeasure measure;

    explicit Bench(const fs::path& home) : folder(home), measure(folder) {
        Require(fs::create_directory(folder), "new private measure folder");
        std::ofstream(folder / "fit.json", std::ios::binary) << kFit;
        Require(ds2vr::RequestPlayerMeasure(folder, now), "arm the fake next opening");
        std::ifstream request(folder / "player-measure-request.txt", std::ios::binary);
        Require(bool(std::getline(request, ticket)) && !ticket.empty(), "the page owns a request");
    }

    enum class DuringCapture { Nothing, Cancel, Replace };
    void Step(DuringCapture action = DuringCapture::Nothing) {
        // A live page sends a signal every five seconds. Its launcher process stays alive even after closing the tab.
        if (page && now % 5000 == 0 && fs::exists(folder / "player-measure-active.txt"))
            std::ofstream(folder / "player-measure-page.txt", std::ios::binary) << ticket << ' ' << now;
        const auto lease = core::MeasureEyeScale(now);
        const auto percent = lease ? static_cast<unsigned>(std::lround(lease * 100)) : base;
        if (lease && (scales.empty() || scales.back() != percent)) scales.push_back(percent);
        if (measure.Wants(now)) {
            if (action != DuringCapture::Nothing) {
                Require(ds2vr::UpdatePlayerMeasure(folder, 1000, now, true), "the launcher accepted cancellation during capture");
                if (action == DuringCapture::Replace)
                    Require(ds2vr::RequestPlayerMeasure(folder, now), "a new request can follow a confirmed cancellation");
            }
            if (!frozen) ++projected;
            const auto low = hz == 80 ? 20 : hz == 72 ? 26 : 34, high = hz == 80 ? 16 : hz == 72 ? 20 : 27;
            const auto rate = changing_scene && now > 130'000 ? low - 12 : percent == 80 ? low : high;
            auto state = core::Json().Add("ok", true).Add("state", "eyes").Add("first_person", true)
                .Add("panel", panel).Add("one_eye", one_eye && !single_unavailable).Add("own_frames", own)
                .Add("frame_generation", external).Add("stereo_unique", projected)
                .Add("sample_tick_ms", now).Add("eye_width", 2160).Add("eye_height", 2016)
                .Add("eye_percent", wrong_scale ? base : percent).Add("render_scale_percent", base)
                .Add("picture_form", one_eye ? "one_eye" : whole ? "whole" : "sharp").Add("display_period_ns", std::llround(1e9 / hz)).Add("pairs_per_second", rate);
            if (limit >= 0) state.Add("pair_limit_hz", limit);
            if (!no_views) {
                const bool single = (one_eye && !single_unavailable) != wrong_views;
                if (!frozen_views) ++(single ? singles : doubles);
                state.Add("views_sent", single ? 1 : 2).Add("one_eye_single", singles).Add("two_view_pairs", doubles);
            }
            if (!whole_status.empty()) state.Raw("picture_whole", whole_status);
            if (support) {
                state.Raw("game_memory", R"({"samples":3,"age_ms":20,"budget_mb":14000,"used_mb":12500})")
                     .Raw("pair_load", R"({"last_pairs":[[0,0,26500],[0,0,26000],[0,0,26200],[0,0,26000]]})");
            }
            const auto pair = R"({"pulse":{"viewport":[0,0,)" + std::to_string(40 * percent) + "," +
                              std::to_string(20 * percent) + "]}}";
            measure.Observe(now, ds2vr::MeasuredStatus(state.Text(), pair, !menu), faults, simulator);
        }
        now += 500;
    }

    void Through(std::uint64_t until) { while (now < until) Step(); }

    core::JsonValue Status(bool running = true) const {
        std::string error;
        auto value = core::ReadJson(ds2vr::PlayerMeasureStatus(folder, running, false, now), error);
        Require(value && value->IsObject(), "measurement status JSON");
        return std::move(*value);
    }

    void FitUnchanged() const {
        std::ifstream fit(folder / "fit.json", std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(fit), {}};
        Require(bytes == kFit, "the measurement never writes the fit");
    }
};

const core::JsonValue& Field(const core::JsonValue& object, const char* key) {
    const auto* field = object.Find(key);
    Require(field != nullptr, std::string("missing field ") + key);
    return *field;
}

void Complete(const fs::path& root, const char* name, unsigned hz, bool simulator, bool timing, bool changing,
              unsigned scale, bool triple, bool single = false, unsigned base = 90) {
    Bench b(root / name);
    b.base = base;
    b.one_eye = single;
    b.hz = hz;
    b.simulator = simulator;
    b.support = timing;
    b.changing_scene = changing;
    Require(Field(b.Status(), "phase").text == "queued", "run starts as opt-in for the next opening");
    b.Through(25'000);
    Require(core::MeasureEyeScale(b.now) == 0 && Field(b.Status(), "phase").text == "warming" &&
            Field(b.Status(), "seconds").number >= 20, "warm-up tells time without overriding the scale");
    b.Through(90'000);
    Require(Field(b.Status(), "phase").text == "measuring" && Field(b.Status(), "visit").number == 2 &&
            Field(b.Status(), "scale").number == 100, "the actual visit and its temporary scale are visible");
    b.Through(175'000);
    const auto answer = b.Status(false);
    Require(Field(answer, "phase").text == "complete" && Field(answer, "seconds").number == 170, "all four visits completed");
    Require(b.scales == std::vector<unsigned>{80, 100, 80}, "both endpoints are visited in ABBA order");
    const auto& result = Field(answer, "result");
    Require(Field(result, "issued").text == "1000" && Field(result, "base_scale").number == b.base &&
            Field(result, "picture").text == (single ? "one_eye" : "sharp"), "bind the result to the opening and picture measured");
    Require(Field(result, "hz").number == hz && Field(result, "scale").number == scale && Field(result, "triple72").yes == triple,
            "the suggestion requires comparable visits, a real headset and a safe time and memory budget");
    Require(Field(result, "comparable").yes == !changing && Field(answer, "simulator").yes == simulator, "the results state their coverage");
    Require(core::MeasureEyeScale(b.now) == 0, "completion releases the temporary scale");
    b.FitUnchanged();

    ds2vr::PlayerMeasure reopened(b.folder);
    Require(!reopened.Wants(b.now), "a later game cannot consume the same request");
}

void EconomyAt80(const fs::path& root) {
    for (const bool economy : {false, true}) {
        core::QuadAt80(economy);
        Bench b(root / (economy ? "80-economy" : "80-standard"));
        b.hz = 80;
        b.limit = economy ? 20 : 27;
        b.Through(175'000);
        const auto state = b.Status();
        const auto& result = Field(state, "result");
        Require(Field(state, "phase").text == "complete" && Field(result, "low_pairs").number == 20 &&
                Field(result, "scale").number == (economy ? 80 : 0) && !Field(result, "triple72").yes,
                "20 measured pairs pass only with the confirmed four-refresh cap");
        b.FitUnchanged();
    }
    {
        Bench b(root / "80-missing-limit");
        b.hz = 80;
        b.Through(40'000);
        Require(Field(b.Status(), "phase").text == "waiting" && b.scales.empty(),
                "the saved 80 Hz option alone cannot certify the current cap");
    }
    for (const int limit : {0, 27}) {
        Bench b(root / (limit ? "80-limit-changed" : "80-limit-lost"));
        b.hz = 80;
        b.limit = 20;
        b.Through(40'000);
        Require(core::MeasureEyeScale(b.now) > 0, "a stable 20 pair cap starts the comparison");
        b.limit = limit;
        b.Step();
        const auto state = b.Status();
        Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "view-changed" &&
                core::MeasureEyeScale(b.now) == 0, "a lost or mismatched cap invalidates the 80 Hz visit");
    }
    core::QuadAt80(false);
}

void Interrupted(const fs::path& root, const char* name, const char* reason, auto interrupt) {
    Bench b(root / name);
    b.Through(40'000);
    Require(core::MeasureEyeScale(b.now) > 0, "the active visit held a temporary scale");
    interrupt(b);
    b.Through(55'000);
    const auto state = b.Status();
    Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == reason && Field(state, "seconds").number > 30 &&
            core::MeasureEyeScale(b.now) == 0, "an interruption removes the override");
    b.FitUnchanged();
}

void CancellationOrder(const fs::path& root) {
    {
        Bench b(root / "cancel-final");
        b.Through(171'000);
        Require(Field(b.Status(), "phase").text == "measuring" && Field(b.Status(), "visit").number == 4,
                "the last comparison has one sample left");
        b.Step(Bench::DuringCapture::Cancel);
        const auto state = b.Status(false);
        Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "cancelled" &&
                !state.Find("result") && core::MeasureEyeScale(b.now) == 0, "an accepted cancellation wins over the final sample");
        b.FitUnchanged();
    }
    {
        Bench b(root / "complete-first");
        b.Through(171'500);
        Require(!ds2vr::UpdatePlayerMeasure(b.folder, 1000, b.now, true) && Field(b.Status(false), "phase").text == "complete",
                "a completed comparison cannot be relabelled as cancelled");
        b.FitUnchanged();
    }
    {
        Bench b(root / "replace-mid-sample");
        b.Through(75'000);
        b.Step(Bench::DuringCapture::Replace);
        b.Step();
        Require(core::MeasureEyeScale(b.now) == 0 && Field(b.Status(), "phase").text == "queued" &&
                ds2vr::UpdatePlayerMeasure(b.folder, 75'000, b.now, false), "the old host cannot renew its scale or retire a later request");
        std::ifstream result(b.folder / "player-measure-result.json", std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(result), {}};
        Require(core::JsonString(bytes, "phase") == "waiting", "the retired host cannot publish over a new request");
        b.FitUnchanged();
    }
}

void HostLifetime(const fs::path& root) {
    const auto folder = root / "abrupt-stop";
    {
        Bench b(folder);
        b.Through(75'000);
        Require(core::MeasureEyeScale(b.now) == 1 && ds2vr::UpdatePlayerMeasure(folder, 1000, b.now, false),
                "the live host and its original page are measuring at 100 percent");
        b.FitUnchanged();
        // The process vanishes without publishing a terminal report.
    }
    Require(fs::exists(folder / "player-measure-active.txt") && core::MeasureEyeScale(75'001) == 0,
            "the active file may outlive the host");
    for (const bool running : {false, true}) {
        const auto status = ds2vr::PlayerMeasureStatus(folder, running, false, 75'002);
        std::string error;
        const auto view = core::ReadJson(status, error);
        Require(view && Field(*view, "phase").text == "stopped" && Field(*view, "why").text == "game-closed",
                "an unrelated restart cannot make old progress look live");
    }
    Require(!ds2vr::UpdatePlayerMeasure(folder, 1000, 75'003, false), "the browser cannot keep a departed host alive");
    Require(ds2vr::RequestPlayerMeasure(folder, 75'004), "an explicit measurement can retire the stale active file");
    ds2vr::PlayerMeasure next(folder);
    Require(next.Wants(75'005) && ds2vr::UpdatePlayerMeasure(folder, 75'004, 75'006, false) &&
            !ds2vr::UpdatePlayerMeasure(folder, 1000, 75'006, true), "only the new page owns the next comparison");
    Require(ds2vr::UpdatePlayerMeasure(folder, 75'004, 75'007, true) && !next.Wants(75'505),
            "the new request can be cancelled normally");

    Bench paused(root / "paused-host");
    paused.Through(75'000);
    Require(Field(paused.Status(), "phase").text == "measuring", "the page still has a valid signal");
    paused.now = 85'000;  // the last page signal was at 70,000
    Require(Field(paused.Status(), "why").text == "page-closed" &&
            !ds2vr::UpdatePlayerMeasure(paused.folder, 1000, paused.now, false) && core::MeasureEyeScale(paused.now) == 0,
            "an inactive page cannot indefinitely show progress while the host is paused");
    paused.FitUnchanged();
}

void Deadline(const fs::path& root) {
    for (const bool accepted : {false, true}) {
        Bench b(root / (accepted ? "last-instant" : "deadline"));
        const auto issued = b.now;
        for (b.now += 5000; b.now < issued + 120'000; b.now += 5000)
            Require(ds2vr::UpdatePlayerMeasure(b.folder, issued, b.now, false), "the page is still here");
        if (!accepted) {
            Require(!b.measure.Wants(b.now) && !ds2vr::UpdatePlayerMeasure(b.folder, issued, b.now, false),
                    "neither a host nor the page can revive a queued request at its deadline");
            Require(core::MeasureEyeScale(b.now) == 0, "no temporary scale on timeout");
        } else {
            Require(b.measure.Wants(b.now - 1), "the host may claim just before the deadline");
            Require(ds2vr::UpdatePlayerMeasure(b.folder, issued, b.now, false), "the active measurement has its own clock");
            b.now += 500;
            b.Through(300'000);
            Require(Field(b.Status(false), "phase").text == "complete", "a late but timely claim still gets a full comparison");
        }
        b.FitUnchanged();
    }
}

void LeaseExpires() {
    core::SetMeasureEyeScale(200, 80);
    Require(core::MeasureEyeScale(1699) == .8f && core::MeasureEyeScale(1700) == 0,
            "a stalled or faulted host cannot leave the scale overridden");
    core::SetMeasureEyeScale(2000, 100);
    Require(core::MeasureEyeScale(2400) == 1, "full scale is a temporary override too");
    core::SetMeasureEyeScale(2400, 85);
    Require(core::MeasureEyeScale(2400) == 0, "the lease accepts only the two measured scales");
}

void PageGone(const fs::path& root, bool cancel) {
    Bench b(root / (cancel ? "page-cancel" : "page-gone"));
    b.Through(75'000);
    Require(core::MeasureEyeScale(b.now) == 1, "second visit has temporarily raised the player's scale");
    b.page = false;
    if (cancel) ds2vr::CancelPlayerMeasure(b.folder);
    b.Through(cancel ? 75'500 : 90'000);
    const auto state = b.Status();
    Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == (cancel ? "cancelled" : "page-closed") &&
            core::MeasureEyeScale(b.now) == 0, "closing the page releases full scale while its process is still alive");
    b.Through(175'000);
    Require(Field(b.Status(), "phase").text == "stopped", "the old measurement never resumes");
    b.FitUnchanged();
}

void BlockedResult(const fs::path& root) {
    Bench b(root / "blocked-result");
    b.Through(75'000);
    Require(core::MeasureEyeScale(b.now) == 1, "the visit is at full scale");
    const auto result = b.folder / "player-measure-result.json";
    const auto locked = CreateFileW(result.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(locked != INVALID_HANDLE_VALUE, "hold the private result against replacement");
    b.Through(79'000);
    CloseHandle(locked);
    const auto stopped = b.Status();
    Require(core::MeasureEyeScale(b.now) == 0 && !fs::exists(b.folder / "player-measure-active.txt") &&
            Field(stopped, "phase").text == "stopped" && Field(stopped, "why").text == "write-error",
            "a blocked progress file must release full scale and report a failed measurement");
    b.Through(175'000);
    Require(core::MeasureEyeScale(b.now) == 0 && Field(b.Status(), "phase").text == "stopped",
            "no resumption or stale recommendation after a write failure");
    b.FitUnchanged();

    const auto empty = root / "no-result";
    Require(fs::create_directories(empty / "player-measure-result.json"), "simulated unwritable result");
    Require(!ds2vr::RequestPlayerMeasure(empty, b.now) && !fs::exists(empty / "player-measure-request.txt") &&
            !fs::exists(empty / "player-measure-page.txt"), "a result that cannot be published must not arm the opening");
}

void OtherMode(const fs::path& root, bool external) {
    Bench b(root / (external ? "external" : "none"));
    b.hz = 72;
    b.own = false;
    b.external = external;
    b.Through(175'000);
    const auto state = b.Status();
    Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "measure-mode" &&
            b.scales.empty() && core::MeasureEyeScale(b.now) == 0, "only the mod's own frames can start a measurement");
    b.FitUnchanged();
}

void WholePicture(const fs::path& root) {
    constexpr auto refused = R"({"asked":true,"on":false,"refused":true})";
    {
        Bench b(root / "whole-refused");
        b.whole = true;
        b.whole_status = R"({"asked":true,"on":true,"refused":false})";
        b.Through(75'000);
        Require(core::MeasureEyeScale(b.now) == 1, "the requested whole picture is measured at full scale");
        b.whole_status = refused;
        b.Step();
        const auto stopped = b.Status();
        Require(Field(stopped, "phase").text == "stopped" && Field(stopped, "why").text == "whole-refused" &&
                core::MeasureEyeScale(b.now) == 0, "a confirmed fallback cannot certify the requested whole picture");
        b.FitUnchanged();
    }
    {
        Bench b(root / "whole-arrives");
        b.whole = true;
        b.whole_status = refused;
        b.Through(8'000);
        Require(Field(b.Status(), "phase").text == "waiting" && core::MeasureEyeScale(b.now) == 0,
                "the initial wait for the game's textures cannot start a visit");
        b.whole_status = R"({"asked":true,"on":true,"refused":false})";
        b.Through(36'000);
        Require(core::MeasureEyeScale(b.now) == 0, "the picture needs a full warm-up after becoming available");
        b.Through(185'000);
        Require(Field(b.Status(), "phase").text == "complete", "a cold wait can recover before the first visit");
        b.FitUnchanged();
    }
    {
        Bench b(root / "whole-unknown");
        b.whole = true;
        b.Through(42'000);  // older report, no field
        for (const auto* status : {R"({"asked":true,"on":false,"refused":false})", R"({"asked":true,"refused":true})",
                                  R"({"asked":false,"on":false,"refused":true})", R"({"asked":true,"on":true,"refused":true})"}) {
            b.whole_status = status;
            b.Step();
            Require(core::MeasureEyeScale(b.now) > 0, "only an explicit, consistent refusal stops a whole picture");
        }
        b.whole_status = R"({"asked":true,"on":true,"refused":false})";
        b.Through(175'000);
        Require(Field(b.Status(), "phase").text == "complete", "unknown room is not a refusal");
    }
    {
        Bench b(root / "single-with-whole-report");
        b.one_eye = true;
        b.whole_status = refused;
        b.Through(175'000);
        Require(Field(b.Status(), "phase").text == "complete", "the whole-picture refusal belongs only to that form");
    }
}

void OneEyePicture(const fs::path& root) {
    constexpr auto refused = R"({"asked":true,"on":false,"refused":true})";
    constexpr auto ready = R"({"asked":true,"on":true,"refused":false})";
    for (const bool missing : {false, true}) {
        Bench b(root / (missing ? "single-no-proof" : "single-wrong-views"));
        b.one_eye = true;
        b.no_views = missing;
        b.wrong_views = !missing;
        b.Through(40'000);
        Require(Field(b.Status(), "phase").text == "waiting" && b.scales.empty(),
                "the name alone cannot prove the number of views submitted");
    }
    {
        Bench b(root / "single-between-polls");
        b.one_eye = true;
        b.doubles = 108;  // prior loading frames do not belong to the comparison
        b.Through(51'000);
        Require(core::MeasureEyeScale(b.now) > 0, "the one-eye visit reached its steady readings");
        ++b.doubles;  // the latest frame is already back to one view by the next poll
        b.Step();
        const auto state = b.Status();
        Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "view-count" &&
                core::MeasureEyeScale(b.now) == 0, "a two-view submission between readings invalidates the comparison");
        b.FitUnchanged();
    }
    {
        Bench b(root / "single-cold-refusal");
        b.one_eye = b.single_unavailable = true;
        b.whole_status = refused;
        b.Through(75'000);
        Require(Field(b.Status(), "phase").text == "waiting" && Field(b.Status(), "seconds").number >= 70 &&
                b.scales.empty() && core::MeasureEyeScale(b.now) == 0,
                "a steady crisper fallback cannot start a visit for the selected One eye");
        b.Through(125'000);
        const auto state = b.Status();
        Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "waiting-timeout" &&
                b.scales.empty() && core::MeasureEyeScale(b.now) == 0, "an unavailable picture leaves no recommendation or override");
        b.FitUnchanged();
    }
    {
        Bench b(root / "single-warm-again");
        b.one_eye = true;
        b.whole_status = ready;
        b.Through(25'000);
        b.single_unavailable = true;
        b.whole_status = refused;
        b.Through(38'000);
        Require(Field(b.Status(), "phase").text == "waiting" && b.scales.empty(), "losing One eye discards the warm-up");
        b.single_unavailable = false;
        b.whole_status = ready;
        b.Through(67'000);
        Require(b.scales.empty() && core::MeasureEyeScale(b.now) == 0, "One eye needs a full warm-up after recovery");
        b.Through(211'000);
        Require(Field(b.Status(), "phase").text == "complete" && b.scales == std::vector<unsigned>{80, 100, 80} &&
                core::MeasureEyeScale(b.now) == 0, "a recovered picture can complete all four visits");
        b.FitUnchanged();
    }
    {
        Bench b(root / "single-lost");
        b.one_eye = true;
        b.whole_status = ready;
        b.Through(75'000);
        Require(core::MeasureEyeScale(b.now) == 1, "One eye is being measured at full scale");
        b.single_unavailable = true;
        b.whole_status = refused;
        b.Step();
        const auto state = b.Status();
        Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "view-changed" &&
                core::MeasureEyeScale(b.now) == 0, "losing One eye stops an active visit at once");
        b.FitUnchanged();
    }
}

void DifferentCard(const fs::path& root) {
    Bench b(root / "different-card");
    b.Through(4'000);
    auto& selection = decima::fsr::selection;
    selection.PlayerGraphicsReady(true);
    Require(selection.Begin({.vendor = 0x1002, .adapter = 42, .hardware = true, .game = true,
                             .functions = true, .marker = true, .room = true, .headset = 42}),
            "the game selected Radeon after the launcher armed the check");
    b.Step();
    const auto state = b.Status();
    Require(Field(state, "phase").text == "stopped" && Field(state, "why").text == "measure-mode" &&
            b.scales.empty() && core::MeasureEyeScale(b.now) == 0, "stop immediately on the actual Radeon route");
    b.FitUnchanged();
}
}  // namespace

int main() try {
    const auto parent = fs::canonical(fs::path(loadertest::PathOf(nullptr)).parent_path());
    const auto root = parent / (L"measure-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    Require(fs::create_directory(root) && root.parent_path() == parent, "new fixture under the test executable");
    Deadline(root);
    CancellationOrder(root);
    HostLifetime(root);
    WholePicture(root);
    OneEyePicture(root);
    BlockedResult(root);
    OtherMode(root, false);
    OtherMode(root, true);
    Complete(root, "single", 90, false, true, false, 80, false, true);
    PageGone(root, true);
    PageGone(root, false);
    Complete(root, "native", 90, false, true, false, 80, false);
    Complete(root, "low-manual", 90, false, true, false, 80, false, false, 50);
    Complete(root, "72hz", 72, false, true, false, 80, true);
    EconomyAt80(root);
    Complete(root, "sim", 72, true, true, false, 0, false);
    Complete(root, "no-timing", 90, false, false, false, 0, false);
    Complete(root, "72-no-timing", 72, false, false, false, 0, false);
    Complete(root, "drift", 90, false, true, true, 0, false);
    Interrupted(root, "panel", "view-changed", [](Bench& b) { b.panel = true; });
    Interrupted(root, "stale", "sample-gap", [](Bench& b) { b.frozen = true; });
    Interrupted(root, "stale-views", "view-count", [](Bench& b) { b.frozen_views = true; });
    Interrupted(root, "stereo-views", "view-count", [](Bench& b) { b.wrong_views = true; });
    Interrupted(root, "mode-changed", "measure-mode", [](Bench& b) { b.own = false; });
    Interrupted(root, "layer-loaded", "measure-mode", [](Bench& b) { b.external = true; });
    Interrupted(root, "menu", "view-changed", [](Bench& b) { b.menu = true; });
    Interrupted(root, "fit", "view-changed", [](Bench& b) { b.base = 95; });
    Interrupted(root, "fault", "game-fault", [](Bench& b) { b.faults = 1; });
    Interrupted(root, "cancel", "cancelled", [](Bench& b) { ds2vr::CancelPlayerMeasure(b.folder); });
    Interrupted(root, "scale-miss", "scale-unconfirmed", [](Bench& b) { b.wrong_scale = true; });
    Interrupted(root, "host-gap", "sample-gap", [](Bench& b) {
        Require(Field(b.Status(false), "why").text == "game-closed", "closing the game reports a stopped measurement");
        b.now += core::kMeasureScaleMs;
    });
    LeaseExpires();
    DifferentCard(root);  // the adapter choice lasts for the process
    Require(root.parent_path() == parent && fs::is_directory(root), "cleanup belongs to this fixture");
    fs::remove_all(root);
    return 0;
} catch (const std::exception& e) {
    loadertest::Fail(e.what());
}
