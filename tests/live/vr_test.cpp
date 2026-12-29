// The real mod's own VR session in the stand-in: the game's picture on a screen, through changes of version and a stop.
#include "sim_lab.h"

using namespace livetest;

int wmain(int argc, wchar_t** argv) {
    Check(argc == 3, "pass the stand-in and the mod");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const auto lab = Stage(sim::RunFolder());
    const auto mod = lab.run / "build" / "mod.dll";
    fs::create_directories(mod.parent_path());
    fs::copy_file(argv[2], mod);
    RunningGame game(argv[1], lab.run, mod, L"--hdr-fixture");
    game.Until("the stand-in's window", [&] { return game.state().presentation_window.load() != 0; });
    game.state().presentation_begin = true;
    game.Until("the first version", [&] { return Has(game.Ask("status"), "\"version\": 1,"); });

    const auto status = [&] { return game.Ask("vr status"); };
    Check(Has(status(), "\"state\": \"off\""), "nothing starts by itself");
    Check(Has(game.Ask("vr on"), "\"on\": true"), "ask for VR without a session of the runner");
    game.Until("the refusal", [&] { return Has(status(), "\"state\": \"failed\""); });
    Check(!fs::exists(lab.run / "state.json") && Has(status(), "no current attended game window"), "OpenXR was never opened: " + status());

    std::ofstream(lab.active) << "{}\n";
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask again with one");
    const auto screen = [&](const std::string& name) {
        game.Until("the game's picture on a screen", [&] {
            const auto now = status();
            if (Has(now, "\"state\": \"failed\"")) Fail(now);
            return Has(now, "\"state\": \"screen\"") && Number(now, "frames") > 3;
        });
        const auto tag = CapturePlane(game, lab.run, name);
        CheckPlane(lab.run / "capture" / (tag + "_left.png"));
        CheckPlane(lab.run / "capture" / (tag + "_right.png"));
    };
    screen("first");

    // The panel opens over the screen on a held menu button, as one more layer after its quad, and closes again.
    const auto panel = [&] { return game.Ask("panel"); };
    const auto quads = [&](const std::string& name) {
        for (unsigned attempt = 0; attempt < 4; ++attempt) {  // a tick that the session skipped composes nothing
            const auto record = Capture(game, lab.run, name + std::to_string(attempt));
            if (Number(record, "layerCount") == 0) continue;
            std::size_t found = 0;
            for (auto at = record.find("\"type\": \"quad\""); at != std::string::npos; at = record.find("\"type\": \"quad\"", at + 1)) ++found;
            return found;
        }
        Fail("the compositor captured nothing: " + name);
    };
    Check(Has(panel(), "\"open\": false") && Number(panel(), "frames") == 0 && Has(status(), "\"panel\": false"), "the panel is shut: " + panel());
    Check(quads("shut") == 1, "and the screen has its quad alone");
    Send(lab.run, "btn menu press 1500");
    game.Until("the panel to open on a held menu button", [&] { return Has(panel(), "\"open\": true"); });
    game.Until("the panel to be drawn", [&] { return Number(panel(), "frames") > 3; });
    Check(Has(status(), "\"panel\": true") && Has(status(), "\"state\": \"screen\""), "the headset still shows the screen: " + status());
    Check(quads("open") == 2, "an open panel is a second layer over the screen");
    Check(Has(panel(), "\"ok\": true") && Has(game.Ask("panel close"), "\"ok\": true"), "it closes on a command");
    game.Until("the panel to shut", [&] { return Has(panel(), "\"open\": false") && Has(status(), "\"panel\": false"); });
    Check(quads("closed") == 1, "and the layer goes with it");

    // The mod times its own work in each of its hooks. In the stand-in only one runs: taking the picture as it is presented.
    const auto times = game.Ask("time");
    const auto show = times.substr(std::min(times.find("\"Show\": "), times.size()));
    Check(Has(times, "\"SourceSet\": {\"calls\": 0") && Number(show, "calls") > 3, "the mod times its own work in each hook: " + times);
    std::printf("the mod's work as the stand-in presents: %s\n", show.substr(0, show.find('}') + 1).c_str());

    const auto changed = std::chrono::steady_clock::now();
    fs::last_write_time(mod, fs::file_time_type::clock::now() + std::chrono::seconds(5));
    game.Until("the next version", [&] { return Has(game.Ask("status"), "\"version\": 2,"); });
    game.Until("its first frames", [&] { return Has(status(), "\"state\": \"screen\"") && Number(status(), "frames") > 0; });
    std::printf("from the new DLL to its picture: %.2f s\n", RunningGame::Since(changed));
    screen("second");

    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked: " + status());
    fs::last_write_time(mod, fs::file_time_type::clock::now() + std::chrono::seconds(10));
    game.Until("another version", [&] { return Has(game.Ask("status"), "\"version\": 3,"); });
    Check(Has(status(), "\"state\": \"off\""), "and stays off in the next one");

    Check(Has(game.Ask("vr on"), "\"ok\": true"), "on once more");
    screen("third");
    std::ofstream(lab.close) << "close\n";
    game.Until("the session to follow the runner's close signal", [&] { return Has(status(), "\"state\": \"failed\""); }, 4);
    Check(game.Close() == 0, "the stand-in exits cleanly");
    return 0;
}
