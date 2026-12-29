// The players' own version.dll in the stand-in: nobody asks it for anything, and VR is on.
//   player_vr_test <fake_game.exe beside the players' version.dll>
#include "sim_lab.h"
#include "core/fit.h"

using namespace livetest;

namespace {

std::string Log(const SimLab& lab) { return sim::ReadShared(lab.run / "ds2vr" / "ds2vr.log"); }

// How many screens stand in the room: the game's picture, and the panel in front of it.
std::size_t Quads(RunningGame& game, const SimLab& lab, const std::string& name) {
    for (unsigned attempt = 0; attempt < 6; ++attempt) {
        const auto record = Capture(game, lab.run, name + std::to_string(attempt));
        if (Number(record, "layerCount") == 0) continue;
        std::size_t found = 0;
        for (auto at = record.find("\"type\": \"quad\""); at != std::string::npos; at = record.find("\"type\": \"quad\"", at + 1)) ++found;
        return found;
    }
    Fail("the compositor captured nothing: " + name);
}

// The game makes its picture long after its start; the stand-in waits here until the mod watches for it.
void Begin(RunningGame& game, const fs::path& local, const char* said) {
    game.Until("the stand-in's window", [&] { return game.state().presentation_window.load() != 0; });
    game.Until(said, [&] { return Has(sim::ReadShared(local / "ds2vr" / "ds2vr.log"), said); });
    game.state().presentation_begin = true;
}

// A game that was updated: one byte more than the build the mod knows.
void UnknownVersion(const fs::path& program, const SimLab& lab) {
    const auto folder = lab.run / "updated";
    fs::create_directories(folder);
    fs::create_directories(lab.run / "updated-local");  // Local AppData is there on every PC, and the log makes only its own folder
    for (const char* name : {"version.dll", "steam_api64.dll"}) fs::copy_file(program.parent_path() / name, folder / name);
    fs::copy_file(program, folder / program.filename());
    std::ofstream(folder / program.filename(), std::ios::binary | std::ios::app) << 'x';
    RunningGame game(folder / program.filename(), lab.run / "updated-local", {}, L"--hdr-fixture");
    Begin(game, lab.run / "updated-local", "unknown build");
    HWND window = nullptr;
    // The dialog may already be discoverable while its static children are still being created.
    game.Until("the warning to name the supported version and the file to remove", [&] {
        for (window = nullptr; (window = FindWindowExW(nullptr, window, L"#32770", L"DS2 VR")) != nullptr;) {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            if (pid != game.pid()) continue;
            for (HWND child = nullptr; (child = FindWindowExW(window, child, L"Static", nullptr)) != nullptr;) {
                wchar_t text[2048]{};
                DWORD_PTR got = 0;  // GetWindowText cannot read a control in a different process.
                if (!SendMessageTimeoutW(child, WM_GETTEXT, std::size(text), reinterpret_cast<LPARAM>(text),
                                         SMTO_ABORTIFHUNG, 250, &got) || !got) continue;
                const std::wstring_view warning(text);
                if (warning.find(L"0.0.0-test") != warning.npos && warning.find(L"version.dll") != warning.npos) return true;
            }
        }
        return false;
    });
    const auto log = sim::ReadShared(lab.run / "updated-local" / "ds2vr" / "ds2vr.log");
    Check(Has(log, "unknown build") && !Has(log, "ready:") && !Has(log, "found all"), "and nothing was looked for in the game: " + log);
    PostMessageW(window, WM_CLOSE, 0, 0);
    Check(game.Close() == 0, "the game runs on and ends as usual");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 2, "pass the stand-in");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const auto lab = Stage(sim::RunFolder());
    const auto fit = lab.run / "ds2vr" / "fit.json";
    {
        RunningGame game(argv[1], lab.run, {}, L"--hdr-fixture");
        Begin(game, lab.run, " is running");
        game.Until("VR to turn itself on", [&] { return Has(Log(lab), "VR is screen"); });
        Check(Has(Log(lab), "VR controller compatibility: off"), "a clean Player starts with normal controller discovery");
        // The headset is worn, so the guide opens by itself, over the game's screen.
        game.Until("the guide", [&] { return Has(Log(lab), "VR: panel opened"); });
        Check(Quads(game, lab, "guide") == 2, "the guide stands before the game's screen");
        Check(!fs::exists(fit) || !Has(sim::ReadShared(fit), "first_steps"), "it is not done with before it was closed");
        Send(lab.run, "btn b press 200");
        game.Until("B to close it", [&] { return Has(Log(lab), "VR: panel closed"); });
        game.Until("the file that remembers", [&] { return fs::exists(fit) && Has(sim::ReadShared(fit), "\"first_steps\": 1"); });
        const auto tag = CapturePlane(game, lab.run, "game");
        CheckPlane(lab.run / "capture" / (tag + "_left.png"));
        CheckPlane(lab.run / "capture" / (tag + "_right.png"));
        Check(game.Close() == 0, "the stand-in exits cleanly with VR on: " + Log(lab));
    }
    fs::remove(lab.run / "ds2vr" / "ds2vr.log");
    auto profile = core::Fit::FromJson(sim::ReadShared(fit));
    Check(profile && profile->Player().guided, "preserve the player's completed guide");
    profile->Player().vr_controller_compatibility = true;
    std::ofstream(fit, std::ios::binary) << profile->Json();
    {
        RunningGame game(argv[1], lab.run, {}, L"--hdr-fixture");
        Begin(game, lab.run, " is running");
        game.Until("VR in the next start", [&] { return Has(Log(lab), "VR is screen"); });
        Check(Has(Log(lab), "VR controller compatibility: on"), "a restart applies the saved controller setting");
        Sleep(5000);
        Check(!Has(Log(lab), "VR: panel opened") && Quads(game, lab, "again") == 1, "the guide does not come back: " + Log(lab));
        // The clean start above created the file. While the real Player has it loaded, prove the panel can replace it.
        const auto saved = sim::ReadShared(fit);
        const auto next = fit.parent_path() / "same-fit.tmp";
        fs::copy_file(fit, next);
        const DWORD error = MoveFileExW(next.c_str(), fit.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                                ? ERROR_SUCCESS : GetLastError();
        Check(game.Close() == 0, "and it exits cleanly again");
        Check(error == ERROR_SUCCESS && !saved.empty() && sim::ReadShared(fit) == saved,
              "existing fit.json must be replaceable while the Player is running, Win32 error " + std::to_string(error));
    }
    UnknownVersion(argv[1], lab);
    return 0;
}
