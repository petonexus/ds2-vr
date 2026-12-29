// A lab of the runner's shape around the simulator a test was given, and what the simulator's pictures must show.
#pragma once

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <fstream>

#include "core/json.h"
#include "running_game.h"

namespace livetest {

// Where a report says `token` itself. One of its parts may use the same word and come first; that one counts when no other does.
inline std::size_t FindOwn(const std::string& report, const std::string& token) {
    int depth = 0;
    for (std::size_t i = 0; i < report.size(); ++i) {
        const char c = report[i];
        if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') --depth;
        else if (c == '"') {
            if (depth == 1 && report.compare(i, token.size(), token) == 0) return i;
            for (++i; i < report.size() && report[i] != '"'; ++i) if (report[i] == '\\') ++i;
        }
    }
    return report.find(token);
}

inline std::uint64_t Number(const std::string& report, const char* key) {
    const auto token = "\"" + std::string(key) + "\": ";
    const auto start = FindOwn(report, token);
    std::uint64_t result = 0;
    if (start != std::string::npos) std::from_chars(report.data() + start + token.size(),
                                                   report.data() + report.size(), result);
    return result;
}

struct SimLab {
    fs::path run, active, close;
};

inline bool Elevated() {
    HANDLE token = nullptr;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return true;
    const auto ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof elevation, &size);
    CloseHandle(token);
    return !ok || elevation.TokenIsElevated != 0;
}

inline bool GitHubActions() { return GetEnvironmentVariableW(L"GITHUB_ACTIONS", nullptr, 0) != 0; }

// A lab of the runner's shape around the simulator the test was given: the host takes a simulator only from a lab that
// holds it. OpenXR ignores XR_RUNTIME_JSON in an administrator's program, and only GitHub's machine has the simulator
// as its runtime. There its own lab is the one. Anywhere else an administrator's program skips (exit code 77).
inline SimLab Stage(const fs::path& test) {
    const bool elevated = Elevated();
    if (elevated && !GitHubActions()) {
        std::puts("skipped: OpenXR ignores the simulator in an administrator's program");
        std::fflush(stdout);
        std::_Exit(77);
    }
    wchar_t manifest[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", manifest, MAX_PATH);
    Check(count && count < MAX_PATH, "the fixture was assigned an OpenXR simulator package");
    const auto source = fs::path(manifest).parent_path();
    if (elevated) {
        Check(source.parent_path().filename() == "xr-sim", "the machine's simulator stands in a lab: " + source.string());
        const auto lab = source.parent_path().parent_path();
        const auto run = lab / "evidence" / "game" / test.filename();
        std::error_code ignored;
        fs::remove_all(run, ignored);
        fs::remove(lab / "active.json", ignored);  // what an earlier case left
        fs::remove(lab / "close", ignored);
        fs::create_directories(run);
        SetEnvironmentVariableW(L"XRSIM_DIR", run.c_str());
        return {run, lab / "active.json", lab / "close"};
    }
    const auto lab = test / "runner-lab";
    const auto package = lab / "xr-sim" / source.filename();
    const auto dll = package / "build" / "bin" / "xrsim.dll";
    const auto path = package / "xr-sim.json";
    fs::create_directories(dll.parent_path());
    fs::copy_file(source / "build" / "bin" / "xrsim.dll", dll);
    fs::copy_file(source / "ready.json", package / "ready.json");
    std::ofstream(path) << core::Json().Add("file_format_version", "1.0.0").Raw("runtime",
        core::Json().Add("name", "xr-sim").Add("library_path", dll.string()).Text()).Text();
    const auto run = lab / "evidence" / "game" / "fixture";
    fs::create_directories(run);
    SetEnvironmentVariableW(L"XR_RUNTIME_JSON", path.c_str());
    SetEnvironmentVariableW(L"XRSIM_DIR", run.c_str());
    return {run, lab / "active.json", lab / "close"};
}

// Gives the simulator one batch of commands. Its time is always newer than the last batch's, as the simulator needs it.
// Returns the batch counter from before, for the caller to wait until it grows.
inline long long Send(const fs::path& run, const std::string& lines) {
    const auto before = sim::StateNumber(run, "cmdSeq");
    const auto temp = run / "fixture-command.tmp";
    std::ofstream(temp, std::ios::binary) << lines << '\n';
    static unsigned serial = 0;
    fs::last_write_time(temp, fs::file_time_type::clock::now() + std::chrono::seconds(++serial));
    fs::rename(temp, run / "command.txt");
    return before;
}

inline std::string Capture(RunningGame& game, const fs::path& run, const std::string& tag) {
    const auto before = Send(run, "capture size 1000 800\ncapture tag " + tag + "\ncapture next 1");
    const auto capture = run / "capture";
    std::string record;
    game.Until("two simulator images and their compositor record", [&] {
        if (sim::StateNumber(run, "cmdSeq") <= before || sim::StateNumber(run, "captureFiniteOutstanding") != 0 ||
            !fs::exists(capture / (tag + "_left.png")) || !fs::exists(capture / (tag + "_right.png"))) return false;
        record = sim::ReadShared(capture / (tag + ".json"));
        return Has(record, "\"layerCount\":");
    });
    return record;
}

// The session can skip a tick when its GPU lists are still busy. Then the simulator composes nothing.
inline std::string CapturePlane(RunningGame& game, const fs::path& run, const std::string& name) {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        const auto tag = name + "-" + std::to_string(attempt);
        const auto record = Capture(game, run, tag);
        if (Number(record, "layerCount") == 0) continue;
        Check(Has(record, "\"type\": \"quad\"") && !Has(record, "\"type\": \"projection\""), "both eyes see one screen: " + tag);
        return tag;
    }
    Fail("the compositor did not capture a screen");
}

inline bool CloseTo(sim::Pixel value, int red, int green, int blue) {
    return std::abs(value.red - red) <= 5 && std::abs(value.green - green) <= 5 && std::abs(value.blue - blue) <= 5;
}

inline void CheckPlane(const fs::path& path) {
    const sim::Picture image(path);
    Check(image.width() == 1000 && image.height() == 800, "the compositor wrote a complete eye picture");
    // The simulated eyes have asymmetric FOVs. Find each eye's plane before sampling its three native bands.
    UINT start = image.width(), end = 0;
    for (UINT x = 0; x < image.width(); ++x) {
        const auto pixel = image.at(x, image.height() / 2);
        if (pixel.green < 20) continue;
        start = std::min(start, x);
        end = x;
    }
    Check(end > start && end - start > 350 && end - start < image.width() - 50, "the plane is bounded in the view");
    const UINT span = end - start;
    const auto low = image.at(start + span / 6, 400), middle = image.at(start + span / 2, 400);
    const auto bright = image.at(start + 5 * span / 6, 400);
    std::printf("HDR10 neutral samples (R): 100 nits=%u, 203 nits=%u, 1000 nits=%u\n", low.red, middle.red, bright.red);
    Check(CloseTo(low, 186, 186, 186) && CloseTo(middle, 240, 240, 240) && CloseTo(bright, 253, 253, 253),
          "PQ luminances map to three distinct SDR tones in the same eye");
    unsigned red = 0;
    for (UINT row = 430; row < 550; row += 2) {
        for (UINT column = start + span * 4 / 9; column < start + span * 5 / 9; column += 2) {
            if (CloseTo(image.at(column, row), 203, 0, 53)) ++red;
        }
    }
    Check(red > 10, "a saturated BT.2020 red is brought inside the BT.709 gamut");
    Check(CloseTo(image.at(15, 15), 0, 0, 0), "the shared image is a bounded plane in space");
}

}  // namespace livetest
