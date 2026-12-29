#include "loader/live/simulator_permit.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <regex>
#include <string_view>

#include "decima/render_stereo.h"
#include "loader/live/command.h"
#include "loader/log.h"
#include "loader/openxr_runtime.h"
#include "loader/sha256.h"

namespace ds2vr {
namespace {

namespace fs = std::filesystem;

fs::path EnvironmentPath(const wchar_t* name) {
    wchar_t path[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableW(name, path, MAX_PATH);
    return count && count < MAX_PATH ? fs::path(path) : fs::path{};
}

bool Regular(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

std::string ReadSmall(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    std::array<char, 4097> bytes{};
    if (!input || input.read(bytes.data(), bytes.size()).gcount() >= static_cast<std::streamsize>(bytes.size())) return {};
    return {bytes.data(), static_cast<std::size_t>(input.gcount())};
}

std::string Compact(std::string_view json) {
    bool quoted = false, escaped = false;
    std::string answer;
    for (const char character : json) {
        if (quoted || !std::isspace(static_cast<unsigned char>(character))) answer += character;
        if (!escaped && character == '"') quoted = !quoted;
        escaped = !escaped && quoted && character == '\\';
    }
    return answer;
}

// simulator.py writes this path using json.dumps' default ASCII escapes.
std::string PathString(const fs::path& path) {
    std::string answer = "\"";
    for (const wchar_t character : path.native()) {
        if (character == L'\\' || character == L'"') answer += '\\';
        if (character >= 32 && character <= 126) answer += static_cast<char>(character);
        else {
            char escape[7]{};
            std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(character));
            answer += escape;
        }
    }
    return answer + '"';
}

HANDLE LockToRead(const fs::path& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

}  // namespace

std::unique_ptr<SimulatorPermit> SimulatorPermit::Verify(std::string& error) {
    error = "the runner did not assign a non-elevated, verified xr-sim session to this process";
    const auto manifest = EnvironmentPath(L"XR_RUNTIME_JSON");
    const auto run = EnvironmentPath(L"XRSIM_DIR");
    if (!(NormalIntegrity() || MachineRuntime() == manifest) || !manifest.is_absolute() || !run.is_absolute() ||
        manifest.filename() != L"xr-sim.json" || manifest.parent_path().parent_path().filename() != L"xr-sim" ||
        run.parent_path().filename() != L"game" || run.parent_path().parent_path().filename() != L"evidence") return {};

    std::error_code failed;
    const auto run_lab = fs::canonical(run.parent_path().parent_path().parent_path(), failed);
    if (failed) return {};
    const auto sim_lab = fs::canonical(manifest.parent_path().parent_path().parent_path(), failed);
    if (failed || run_lab != sim_lab) return {};
    const auto dll = manifest.parent_path() / L"build" / L"bin" / L"xrsim.dll";
    const auto ready = manifest.parent_path() / L"ready.json";
    if (!Regular(manifest) || !Regular(dll) || !Regular(ready)) return {};

    std::unique_ptr<SimulatorPermit> sim(new SimulatorPermit);
    sim->manifest_ = manifest;
    sim->active_ = run_lab / L"active.json";
    sim->close_ = run_lab / L"close";
    if (!sim->Staged()) {
        error = "the runner has no current attended game window";
        return {};
    }

    sim->manifest_read_ = LockToRead(manifest);
    sim->runtime_read_ = LockToRead(dll);
    if (sim->manifest_read_ == INVALID_HANDLE_VALUE || sim->runtime_read_ == INVALID_HANDLE_VALUE) return {};
    const std::string expected = "{\"file_format_version\":\"1.0.0\",\"runtime\":{\"name\":\"xr-sim\",\"library_path\":" +
        PathString(dll) + "}}";
    if (Compact(ReadSmall(manifest)) != expected) {
        error = "the graphics loader manifest does not identify the prepared xr-sim DLL";
        return {};
    }

    const auto record = Compact(ReadSmall(ready));
    const std::regex ready_record(R"ready(\{"commit":"([0-9a-f]{40})","dll":"([0-9a-f]{64})"\})ready");
    std::smatch fields;
    if (!std::regex_match(record, fields, ready_record)) return {};
    const auto package = manifest.parent_path().filename().string();
    if (package.size() != 17 || !package.starts_with(fields[1].str().substr(0, 8) + "-")) return {};
    DWORD windows_error = 0;
    std::string digest;
    if (!Sha256Hex(dll.c_str(), digest, windows_error) || digest != fields[2].str()) {
        error = "the assigned simulator DLL is different from its prepared SHA-256";
        return {};
    }
    error.clear();
    return sim;
}

SimulatorPermit::~SimulatorPermit() {
    if (runtime_read_ != INVALID_HANDLE_VALUE) CloseHandle(runtime_read_);
    if (manifest_read_ != INVALID_HANDLE_VALUE) CloseHandle(manifest_read_);
}

bool SimulatorPermit::Staged() const {
    if (!Regular(active_)) return false;
    const DWORD closing = GetFileAttributesW(close_.c_str());
    return closing == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}

namespace {

// A session in the headset, which Marco allowed for this one opening: the runner says so in its marker and names its run
// folder here. Then the runtime is the one that this PC uses for every program.
std::string Headset(const fs::path& run) {
    const auto lab = run.parent_path().parent_path().parent_path();
    std::error_code closing;
    if (run.parent_path().filename() != L"game" || run.parent_path().parent_path().filename() != L"evidence" ||
        Compact(ReadSmall(lab / L"active.json")).find("\"headset\":true") == std::string::npos ||
        fs::exists(lab / L"close", closing) || closing) return Refuse("the runner has no headset session open");
    const auto manifest = MachineRuntime();
    if (!manifest.is_absolute() || !Regular(manifest)) return Refuse("this PC has no OpenXR runtime of its own");
    return core::Json().Add("ok", true).Add("headset", true).Add("manifest", Utf8(manifest.wstring()))
        .Add("drew_pairs", decima::RendererRestoration() == decima::RenderLeaseState::Restored).Text();
}

// The mod opens its VR session only with this answer, and asks again while it runs.
const Register simulator("simulator", "the OpenXR runtime this session may use, or why there is none", [](Live&, const Words&) {
    if (const auto run = EnvironmentPath(L"DS2VR_HEADSET"); !run.empty()) return Headset(run);
    static std::mutex lock;
    static std::unique_ptr<SimulatorPermit> permit;
    const std::lock_guard guard(lock);
    std::string error = "the session is closing";
    if (permit && !permit->Staged()) permit.reset();
    else if (!permit) permit = SimulatorPermit::Verify(error);
    if (!permit) return Refuse(error);
    return core::Json().Add("ok", true).Add("manifest", Utf8(permit->manifest().wstring()))
        .Add("drew_pairs", decima::RendererRestoration() == decima::RenderLeaseState::Restored).Text();
});

}  // namespace

}  // namespace ds2vr
