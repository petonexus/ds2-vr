// The mod's own frames between two pairs, in the stand-in game and the simulated headset (live_vr_own).
#include <windows.h>

#include "vr_eyes_bench.h"

using namespace livetest;

namespace {

// The mod makes the frames between two pairs. It must open like any session, show the game's own picture for as long as it has
// no motion, make true frames once it has, and never cost the headset its picture.
void Own(const fs::path& stand_in, const fs::path& mod) {
    Check(SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1"), "the launcher's choice");
    Check(SetEnvironmentVariableW(L"DS2VR_TRIPLE_72", L"1"), "the Dev launcher requests economy at 72 Hz");
    Bench bench(stand_in, mod, 110, true);
    SetEnvironmentVariableW(L"DS2VR_TRIPLE_72", nullptr);
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", nullptr);
    auto& game = bench.game();
    Check(Has(game.Ask("pictures every 2"), "\"ok\": true"), "the game draws a pair for every third refresh");
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    Check(Has(game.Ask("vr triple72"), "\"triple72\": true"), "Dev passes its economy choice to the session");
    Check(Has(game.Ask("vr triple72 0"), "\"triple72\": false"), "the running session can still change the choice");
    const auto grew = [&](unsigned ms) {
        const auto before = bench.Status();
        Sleep(ms);
        const auto after = bench.Status();
        return [=](const char* key) { return static_cast<int>(Number(after, key) - Number(before, key)); };
    };
    auto status = bench.Status();
    Check(Has(status, "\"own_frames\": true") && Number(status, "own_made") == 0, "the mode is on, with nothing to make a frame from: " + status);
    Check(Number(status, "render_scale_percent") == 80, "it draws at the share of its own: " + status);
    CheckPair(Shot(bench, "own-plain"), "no motion yet");

    std::uint64_t refused = 0;  // frames of the headset that this test itself made fail
    const auto makes = [&](const char* when) {
        Check(Has(game.Ask("motion on"), "\"ok\": true"), "the game gives its depth and motion");
        game.Until("frames of the mod's own", [&] {
            const auto now = bench.Status();
            if (bench.Failed(now)) Fail(now);
            return Number(now, "own_made") > 20;
        });
        const auto more = grew(2000);
        std::printf("%s, in 2 s: %d pairs, %d frames, %d made, %d plain, %d repeated\n", when, more("pairs"), more("frames"), more("own_made"),
                    more("own_plain"), more("frames_repeated"));
        Check(more("own_made") > more("pairs") && more("frames") > 2 * more("pairs"), std::string("two frames in three are made: ") + when);
        Check(Number(bench.Status(), "xr_failures") == refused, "the runtime takes them all");
    };
    Check(Has(game.Ask("time card start"), "\"capturing\": true"), "mark only this stretch of the headset queue");
    makes("first");
    Check(Has(bench.Status(), "\"draw_qpc\": ["), "the source pairs carry their unrounded camera clocks during the sample");
    Check(Has(game.Ask("time card stop"), "\"capturing\": false"), "close the window without waiting on the card");
    CheckMotion(bench);
    const auto since = Number(bench.Status(), "frames");
    game.Until("the outstanding timestamp slots to come around again", [&] { return Number(bench.Status(), "frames") > since + 40; });
    const auto measured = game.Ask("time card");
    Check(Has(measured, "\"eyes\": {") && Number(measured, "issued") == 0, "the stand-in has no DLSS pass: " + measured);
    const auto eyes = measured.substr(measured.find("\"eyes\": {"));
    Check(!Number(eyes, "pending") && Number(eyes, "valid") > 20 && Has(eyes, "\"generated\": {") &&
              !Has(bench.Status(), "\"draw_qpc\": ["), "measured the generated pictures and stopped collecting camera stamps: " + eyes);

    // The stand-in reports the input scale passed through the panel and the actual OpenXR pacing.
    // It has no DLSS render pass, so neither the pixel count nor sharpness can be measured here.
    for (const int p : {50, 65, 75, 100, 80}) {
        Check(Has(game.Ask("panel set render_scale_percent " + std::to_string(p)), "\"ok\": true"), "set the manual input scale");
        game.Until("the panel scale to reach the active eyes", [&] {
            const auto reply = bench.Status();
            return Number(reply, "render_scale_percent") == p && std::abs(Double(reply, "eye_percent") - p) < .01;
        });
        std::printf("active eye scale %d%%\n", p);
    }
    const auto pace = [&](int hz, int pairs) {
        bench.Sim("refresh " + std::to_string(hz));
        game.Until("OpenXR and the stereo clock to agree at " + std::to_string(hz) + " Hz", [&] {
            const auto reply = bench.Status();
            return std::abs(Double(reply, "display_period_ns") * hz - 1e9) < 1e6 &&
                   Double(reply, "pair_limit_hz") == pairs;
        });
        std::printf("OpenXR %d Hz, limit %d pairs/s\n", hz, pairs);
    };
    pace(72, 36);
    Check(Has(game.Ask("vr triple72 1"), "\"triple72\": true"), "prefer economy when the runtime is at 72 Hz");
    pace(72, 24);
    pace(80, 27);  // the clock reports the nearest whole number
    pace(120, 30);
    pace(90, 30);
    Check(Has(game.Ask("vr triple72 0"), "\"triple72\": false"), "restore standard 72 Hz pacing");

    // A menu, and back. Then a new version of the mod, as a build makes one.
    Check(Has(game.Ask("showing flat"), "\"ok\": true"), "the game shows a menu");
    bench.WaitScreen();
    Check(Has(game.Ask("showing pair"), "\"ok\": true"), "the game draws two eyes again");
    bench.WaitEyes();
    makes("after a menu");
    Check(Has(game.Ask("motion off"), "\"ok\": true"), "the game gives no motion any more");
    Sleep(300);
    const auto without = grew(1000);
    Check(without("own_made") == 0 && without("frames") > 20, "with none, the headset gets the game's own pictures");
    CheckPair(Shot(bench, "own-without"), "motion gone");
    const auto held = [&](bool yes) {
        game.Until(yes ? "the pace that leaves room for made frames" : "the game's own pace",
                   [&] { return (Number(bench.Status(), "pair_limit_hz") > 0) == yes; });
    };
    held(false);
    makes("after a while without");
    held(true);
    const auto version = bench.Version();
    bench.Touch();
    game.Until("the next version", [&] { return bench.Version() > version; });
    Check(Has(game.Ask("pictures every 2"), "\"ok\": true"), "as slow a game as before");
    bench.WaitEyes();
    makes("in the next version");

    // The card gives this mode no queue: VR opens once more, with it.
    // (on a busy computer the answer comes before the shaders that compile are done)
    const auto off = [&] {
        game.Ask("vr off");
        game.Until("VR to stop when asked", [&] { return Has(bench.Status(), "\"state\": \"off\""); });
    };
    Check(Has(game.Ask("time card start"), "\"capturing\": true"), "a trial that gets interrupted by closing VR");
    off();
    const auto ended = game.Ask("time card");
    Check(Has(ended, "\"capturing\": false") && Has(ended, "\"game\": {\"run\": 0") && Has(ended, "\"eyes\": {\"run\": 0") &&
              !Has(bench.Status(), "\"draw_qpc\": ["), "closing VR cancels both samples: " + ended);
    Check(Has(game.Ask("refuse queue"), "\"ok\": true") && Has(game.Ask("vr on"), "\"ok\": true"), "the mode cannot open");
    bench.WaitEyes();
    status = bench.Status();
    Check(Has(status, "\"own_frames\": true"), "both eyes are up, with the mode: " + status);
    makes("after an opening that failed");

    // An error in the middle of the game, long after the first made picture: the mode was not to blame.
    const auto opened_again = [&] {
        const auto log = sim::ReadShared(bench.lab().run / "ds2vr" / "ds2vr.log");
        int count = 0;
        for (std::size_t at = 0; (at = log.find("opening again with the mod's own frames", at)) != std::string::npos; ++at) ++count;
        return count;
    };
    const auto fails = [&](const char* when) {
        const int before = opened_again();
        ULONGLONG asked = 0;
        ++refused;
        game.Until(when, [&] {
            if (opened_again() > before || Has(bench.Status(), "\"own_frames\": false")) return true;
            // The soft picture behind the eyes has a list of its own. When that is the refused one the session rightly goes on: refuse another.
            if (GetTickCount64() - asked < 1000) return false;
            Check(Has(game.Ask("refuse list"), "\"ok\": true"), "the card refuses what the headset's thread drew");
            asked = GetTickCount64();
            return false;
        });
        bench.WaitEyes();
    };
    Sleep(5500);
    fails("the session after an error of the headset");
    makes("after an error of the headset");
    Sleep(5500);
    fails("the same once more");
    Check(Has(bench.Status(), "\"own_frames\": true") && Has(bench.Status(), "\"own_frames_off\": \"\""), "still with the mode: " + bench.Status());

    // Twice in a row, soon after each opening: VR goes on without it and says why.
    fails("an early error");
    Check(Has(bench.Status(), "\"own_frames\": true"), "the first early error is tried again: " + bench.Status());
    fails("the session without the mode");
    status = bench.Status();
    Check(Has(status, "\"own_frames\": false") && !Has(status, "\"own_frames_off\": \"\""), "the second gives it up: " + status);
    CheckPair(Shot(bench, "own-given-up"), "the ordinary picture");
    const auto after = grew(1000);
    Check(after("frames") > 30 && after("pairs") > 5 && after("own_made") == 0, "the headset goes on: " + bench.Status());
    off();

    // What makes the frames cannot be made: the same session goes on with the game's pictures, at the game's pace.
    Check(Has(game.Ask("refuse shader"), "\"ok\": true") && Has(game.Ask("vr on"), "\"ok\": true"), "the card refuses a shader");
    bench.WaitEyes();
    held(false);
    const auto bare = grew(1000);
    Check(bare("frames") > 30 && bare("pairs") > 5 && bare("own_made") == 0 && Has(bench.Status(), "\"own_frames\": true"),
          "the headset goes on: " + bench.Status());
    const auto log = sim::ReadShared(bench.lab().run / "ds2vr" / "ds2vr.log");
    for (const char* line : {"makes the frames between two pairs", "opening again without the mod's own frames", "makes no frames of its own"})
        Check(Has(log, line), std::string("the log says it: ") + line);
    Check(Has(game.Ask("motion off"), "\"ok\": true"), "no more motion");
    off();

    // The runner's word is the last one: nothing opens again.
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "VR once more");
    bench.WaitEyes();
    std::ofstream(bench.lab().close) << "close\n";
    game.Until("the session to follow the runner's close signal", [&] { return bench.Failed(bench.Status()); });
    Check(Has(bench.Status(), "\"own_frames\": true"), "the mode was not to blame: " + bench.Status());
    Check(game.Close() == 0, "the stand-in exits cleanly");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 3, "pass the stand-in and the mod");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    Own(argv[1], argv[2]);
    return 0;
}
