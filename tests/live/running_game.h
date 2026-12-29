// The stand-in game as another process, driven the way the tools drive the real one: through the host's pipe.
#pragma once

#include "../sim/harness.h"
#include "game.h"

namespace livetest {

using sim::Check;
using sim::Fail;
namespace fs = std::filesystem;

class RunningGame {
public:
    // `program` is started in its own folder, with `local` as its LOCALAPPDATA and `mod` as the DLL its host follows.
    RunningGame(const fs::path& program, const fs::path& local, const fs::path& mod, const std::wstring& arguments = {}) {
        log_ = local / "ds2vr" / "ds2vr.log";
        SetEnvironmentVariableW(L"LOCALAPPDATA", local.c_str());
        SetEnvironmentVariableW(L"DS2VR_MOD", mod.c_str());
        // Whatever ends this test ends the game too.
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        std::wstring line = L"\"" + program.wstring() + L"\" --seconds 110 " + arguments;
        STARTUPINFOW start{sizeof start};
        if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                            program.parent_path().c_str(), &start, &process_)) {
            Fail("the game does not start: " + std::to_string(GetLastError()));
        }
        AssignProcessToJobObject(job_, process_.hProcess);
        ResumeThread(process_.hThread);
        Until("the game to share its state", [&] {
            const HANDLE memory = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, fakegame::StateName(process_.dwProcessId).c_str());
            if (!memory) return false;
            state_ = static_cast<fakegame::State*>(MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, sizeof *state_));
            return state_ != nullptr;
        });
    }

    fakegame::State& state() { return *state_; }
    DWORD pid() const { return process_.dwProcessId; }
    bool alive() const { return WaitForSingleObject(process_.hProcess, 0) == WAIT_TIMEOUT; }

    // Waits for `done`, and fails when it takes too long or the game ends meanwhile.
    template <typename Done>
    void Until(const std::string& what, Done done, double seconds = 20) {
        const auto start = std::chrono::steady_clock::now();
        while (!done()) {
            if (!alive()) Fail("the game ended while waiting for " + what);
            if (Since(start) > seconds) Fail("timed out waiting for " + what + "\n" + sim::ReadShared(log_));
            Sleep(5);
        }
    }

    std::string Ask(const std::string& request) {
        const std::wstring name = L"\\\\.\\pipe\\ds2vr-" + std::to_wstring(process_.dwProcessId);
        HANDLE pipe = INVALID_HANDLE_VALUE;
        Until("the pipe", [&] {
            pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            return pipe != INVALID_HANDLE_VALUE;
        });
        const std::string line = request + "\n";
        DWORD count = 0;
        WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &count, nullptr);
        std::string answer;
        char piece[4096];
        while (!answer.ends_with('\n')) {
            DWORD available = 0;
            Until("reply to " + request, [&] {
                return !PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) || available != 0;
            });
            if (!available || !ReadFile(pipe, piece, sizeof piece, &count, nullptr) || !count)
                Fail("broken pipe for " + request + ", Windows error " + std::to_string(GetLastError()) + Ending() + "\n" +
                     sim::ReadShared(log_));
            answer.append(piece, count);
        }
        CloseHandle(pipe);
        return answer;
    }

    // Closes the game the way a player does and returns its exit code.
    DWORD Close() {
        state_->quit = true;
        if (WaitForSingleObject(process_.hProcess, 20000) != WAIT_OBJECT_0) Fail("the game does not close");
        DWORD code = 0;
        GetExitCodeProcess(process_.hProcess, &code);
        return code;
    }

    static double Since(std::chrono::steady_clock::time_point start) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

private:
    // A pipe also breaks because the game died, which it does a little before its process object says so.
    std::string Ending() const {
        DWORD code = 0;
        if (WaitForSingleObject(process_.hProcess, 3000) != WAIT_OBJECT_0) return ", the game still runs";
        GetExitCodeProcess(process_.hProcess, &code);
        return ", the game ended with " + std::to_string(code);
    }

    fs::path log_;
    HANDLE job_ = nullptr;
    PROCESS_INFORMATION process_{};
    fakegame::State* state_ = nullptr;
};

inline bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace livetest
