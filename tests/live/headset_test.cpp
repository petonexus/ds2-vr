// Who may use this PC's own OpenXR runtime: only a game that the runner opened for the headset. No runtime is started.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "loader/live/command.h"

namespace {

namespace fs = std::filesystem;

void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what.c_str());
    std::exit(1);
}

void Write(const fs::path& file, const char* text) { std::ofstream(file, std::ios::binary) << text; }

}  // namespace

int main() {
    const auto lab = fs::temp_directory_path() / ("ds2vr-headset-" + std::to_string(GetCurrentProcessId()));
    const auto run = lab / "evidence" / "game" / "20260101-000000";
    fs::create_directories(run);
    auto& log = *new ds2vr::Log;
    auto& host = *new ds2vr::Host(log, L"", {}, {});
    auto& live = *new ds2vr::Live{host, *new ds2vr::Reloader(host, {})};
    const auto has = [&](const char* part) {
        const auto answer = ds2vr::Respond(live, "simulator");
        std::printf("%s\n", answer.c_str());
        return answer.find(part) != std::string::npos;
    };
    Check(has("verified xr-sim session"), "without a word of the headset only the simulator will do");
    SetEnvironmentVariableW(L"DS2VR_HEADSET", run.c_str());
    Check(has("no headset session open"), "the name of a run folder alone opens nothing");
    Write(lab / "active.json", R"({"words": "the bench", "standing": true})");
    Check(has("no headset session open"), "nor does a session of the bench");
    Write(lab / "active.json", R"({"words": "yes, in the headset", "open_only": true, "headset": true, "child": {"pid": 1}})");
    wchar_t runtime[MAX_PATH]{};
    DWORD bytes = sizeof runtime;
    const bool installed = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ, nullptr,
                                        runtime, &bytes) == ERROR_SUCCESS && fs::exists(runtime);
    Check(installed ? has("\"headset\": true") && has("\"manifest\"") : has("no OpenXR runtime"), "the one Marco allowed gets this PC's runtime");
    Write(lab / "close", "");
    Check(has("no headset session open"), "and loses it when the game is asked to close");
    fs::remove_all(lab);
    return 0;
}
