// The two-eye path of the mod's own VR session, in the stand-in with the simulator and a fixture mod that answers for the
// game (vr_eyes_mod.cpp):
//   eyes     the game's picture in both eyes, its lens, the head, the hands and the controls, a screen and back
//   swaps    thirty new versions in a row with VR on, or as many as DS2VR_SWAPS says
//   faults   a fault in the session, a version that does not start, a game that stops showing pictures
//   layer    a game slower than the headset, without and then with the frame-generation layer's module in the process
//   ofxr     optional run with the actual API layer enabled through the OpenXR loader
//   vr_eyes_test <stand-in> <mod> <mod that does not start> <case> [the layer's module, for layer]
#include <windows.h>

#include <psapi.h>
#include <tlhelp32.h>

#include <array>
#include <bit>
#include <cmath>
#include <functional>
#include <numbers>
#include <set>

#include "core/pad_lease.h"
#include "vr_eyes_bench.h"

using namespace livetest;

namespace {

// What small_headset.json says of the headset: the tangents of each eye's field, and the size of its picture.
struct Headset {
    double tangents[2][4];  // per eye: left, right, down, up
    double width, height;
};

Headset ReadHeadset() {
    wchar_t path[MAX_PATH]{};
    Check(GetEnvironmentVariableW(L"XRSIM_HEADSET_CONFIG", path, MAX_PATH) != 0, "the test was given a small headset");
    std::ifstream file(path);
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    const auto each = [&](const std::string& key) {  // one number for each eye
        std::vector<double> numbers;
        for (auto at = text.find("\"" + key + "\""); at != std::string::npos; at = text.find("\"" + key + "\"", at + 1)) {
            numbers.push_back(Double(text.substr(at - 1), key));
        }
        Check(numbers.size() == 2, "the headset's file has " + key + " for both eyes");
        return numbers;
    };
    Headset headset{};
    const char* keys[]{"angleLeft", "angleRight", "angleDown", "angleUp"};
    for (unsigned side = 0; side < 4; ++side) {
        for (unsigned eye = 0; eye < 2; ++eye) headset.tangents[eye][side] = std::tan(each(keys[side])[eye]);
    }
    headset.width = each("recommendedImageRectWidth")[0];
    headset.height = each("recommendedImageRectHeight")[0];
    return headset;
}

// Every frame while `change` happens: one kind of picture darkens, the other comes out of the dark, and no frame is half of
// each. At full light each is whole.
void Across(Bench& bench, const std::string& tag, const std::function<void()>& change) {
    constexpr unsigned kFrames = 32;
    auto& game = bench.game();
    const auto failures = sim::StateNumber(bench.lab().run, "captureFailures");
    const auto before = Send(bench.lab().run, "capture size 500 400\ncapture tag " + tag + "\ncapture next " + std::to_string(kFrames));
    change();
    game.Until("the frames of the compositor", [&] {
        return sim::StateNumber(bench.lab().run, "cmdSeq") > before && sim::StateNumber(bench.lab().run, "captureFiniteOutstanding") == 0;
    });
    Check(sim::StateNumber(bench.lab().run, "captureFailures") == failures, "the compositor kept every picture of the run");
    std::set<std::string> names;
    for (const auto& entry : fs::directory_iterator(bench.capture())) {
        const auto name = entry.path().stem().string();
        if (entry.path().extension() == ".json" && name.starts_with(tag + "_f")) names.insert(name);
    }
    struct Frame { bool pair; int light; };
    std::vector<Frame> frames;
    for (const auto& name : names) {
        const auto record = sim::ReadShared(bench.capture() / (name + ".json"));
        if (Number(record, "layerCount") == 0) continue;
        const auto look = Read(bench.capture(), name, record);
        int light = 0;  // the right half of the game's picture is as blue as it can be
        for (UINT x = 0; x < look.right->width(); x += 5) light = std::max<int>(light, look.right->at(x, look.right->height() / 2).blue);
        frames.push_back({look.projection(), light});
        if (light >= 254) look.projection() ? CheckPair(look, name) : CheckScreen(look, name);
    }
    std::string seen;
    for (const auto& frame : frames) seen += (frame.pair ? " p" : " s") + std::to_string(frame.light);
    Check(frames.size() > kFrames / 2 && frames.back().light >= 254, "the run ends with a whole picture:" + seen);
    unsigned changes = 0, dark = 0, fading = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        dark += frames[i].light < 8;
        fading += frames[i].light < 254;
        if (i == 0 || frames[i].pair == frames[i - 1].pair) continue;
        ++changes;
        // Each picture the simulator keeps holds the session up for longer than half a fade, so the old kind may darken
        // unseen between two of them. The new kind must still come out of the dark.
        Check(frames[i].light < 250, "the other comes out of the dark:" + seen);
    }
    std::printf("across %s:%s\n", tag.c_str(), seen.c_str());
    // How many pictures a fade takes depends on how fast the simulator keeps them, so its end is what counts: the run ends
    // with a whole picture, checked above.
    Check(changes == 1 && dark <= 3 && fading >= 2, "one change, a fade, and no more than a moment of dark:" + seen);
}

// Waits until what the session sent to the game last is what the test wants.
template <typename Wanted>
void Hear(Bench& bench, const char* what, Wanted wanted) {
    bench.game().Until(what, [&] { return wanted(bench.Heard()); });
}

bool Close(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

void Eyes(const fs::path& stand_in, const fs::path& mod) {
    Bench bench(stand_in, mod);
    auto& game = bench.game();
    const auto headset = ReadHeadset();
    Check(Has(bench.Status(), "\"state\": \"off\""), "nothing starts by itself");
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    auto status = bench.Status();
    // Each eye is half of the stand-in's picture of 1280 x 720, pixel for pixel, whatever the headset would like.
    Check(Number(status, "eye_width") == 640 && Number(status, "eye_height") == 720 && headset.width != 640 &&
          Number(status, "pairs") > 0, "the eyes are as big as the game draws them, and the game drew pairs: " + status);
    Check(Number(status, "eyes_after_ms") > 0 && Number(status, "eyes_after_ms") < 2000 * kPatience, "both eyes were up in less than two seconds: " + status);

    // Two views of one frame, the left half in the left eye, the right half in the right.
    const auto pair = Shot(bench, "pair");
    CheckPair(pair, "pair");
    Check(Number(pair.record, "viewCount") == 2 && Has(pair.record, "\"imageArrayIndex\": 0") &&
          Has(pair.record, "\"imageArrayIndex\": 1"), "the layer has two views, each in its own image");

    // The lens of the runtime reaches the game, as the headset's file and the simulator's own state say it.
    auto heard = bench.Heard();
    for (unsigned eye = 0; eye < 2; ++eye) {
        const auto sent = Numbers(core::JsonString(heard, eye ? "right_tangents" : "left_tangents"));
        Check(sent.size() == 4 && Close(sent[0], headset.tangents[eye][0], 0.002) && Close(sent[1], headset.tangents[eye][1], 0.002) &&
              Close(sent[2], headset.tangents[eye][2], 0.002) && Close(sent[3], headset.tangents[eye][3], 0.002),
              "the field of each eye is the headset's: " + heard);
    }
    Check(Close(Double(heard, "separation_mm"), Double(bench.State(), "ipdMm"), 0.1), "the eyes are as far apart as the simulator says");
    bench.Sim("ipd 70");
    Hear(bench, "the distance between the eyes to follow the simulator", [](const std::string& now) {
        return Close(Double(now, "separation_mm"), 70, 0.1);
    });
    game.Until("the session and the simulator to say 70 mm", [&] {
        return Close(Double(bench.Status(), "separation_mm"), 70, 0.1) && Close(Double(bench.State(), "ipdMm"), 70, 0.01);
    });
    CheckPair(Shot(bench, "wide"), "wide");

    // What the game does not draw twice stands on a screen, whole, before both eyes. And back.
    Across(bench, "to-screen", [&] { Check(Has(game.Ask("showing flat"), "\"ok\": true"), "the game shows a menu"); });
    bench.WaitScreen();
    for (unsigned i = 0; i < 3; ++i) CheckScreen(Shot(bench, "screen" + std::to_string(i)), "screen");
    Across(bench, "to-eyes", [&] { Check(Has(game.Ask("showing pair"), "\"ok\": true"), "the game draws two eyes again"); });
    bench.WaitEyes();
    CheckPair(Shot(bench, "again"), "again");
    const auto activity = bench.Heard();
    Check(Number(activity, "pair_renewals") > 0 && Number(activity, "pair_reports") == 0,
          "a running pair is renewed without asking for the full camera report");

    // While the game changes from one to the other, the picture before stays.
    Check(Has(game.Ask("showing changing"), "\"ok\": true"), "the game is changing");
    Sleep(150);
    const auto held = Number(bench.Status(), "pictures");
    const auto before = CheckPair(Shot(bench, "held-first"), "held first");
    Sleep(300);
    Check(Number(bench.Status(), "pictures") == held && CheckPair(Shot(bench, "held-later"), "held later") == before,
          "no picture of a game in change is taken: it shows the one before");
    Check(Has(game.Ask("showing pair"), "\"ok\": true"), "the game is done");
    bench.WaitEyes();

    // The pictures stop on the screen while first person is held: it is let go once, and both eyes come back after it.
    Check(Has(game.Ask("showing flat"), "\"ok\": true"), "the game shows a menu once more");
    bench.WaitScreen();
    Check(Has(game.Ask("showing changing"), "\"ok\": true"), "the menu closes and no picture comes");
    game.Until("first person to be let go", [&] {
        const auto now = bench.Status();
        return Has(core::JsonString(now, "screen_reason"), "pictures had stopped") && Has(now, "\"first_person\": false");
    });
    Check(Has(game.Ask("showing pair"), "\"ok\": true"), "the pictures are back");
    bench.WaitEyes();
    Check(core::JsonString(bench.Status(), "screen_reason").empty(), "both eyes leave no reason for a screen");

    // The player's body reaches the game. A hand first, with the head where it began. What the game is sent is relative to
    // the neutral eyes. Only the reference for posing the shoulders stays 10 cm ahead of the body.
    const auto neutral = Array(bench.State(), "pos");
    Check(neutral.size() == 3, "the simulator says where the head is");
    const auto line = [&](const char* key) { return Numbers(core::JsonString(bench.Heard(), key)); };
    const auto sent = [&](const char* key, std::size_t at, double wanted) {  // `key`'s number `at`
        return Close(Numbers(core::JsonString(bench.Heard(), key)).at(at), wanted, 0.01);
    };
    // The line has the lease, the tick, the head (7 numbers) and each hand (7, and 3 for the fingers).
    constexpr std::size_t kLeft = 9, kRight = 19;
    bench.Sim("hand r grip pos 0.35 1.45 -0.5");
    game.Until("the right hand to arrive", [&] {
        return line("arms").size() == kRight + 10 && sent("arms", kRight, 0.35 - neutral[0]) &&
               sent("arms", kRight + 1, 1.45 - neutral[1]) && sent("arms", kRight + 2, -0.5 - neutral[2]);
    });
    Check(Close(line("arms")[kLeft], -0.2, 0.01), "the left hand stayed where it was");
    Check(sent("arms", 4, -0.1) && sent("head", 9, 0.0), "the torso keeps its neck offset, the view is over the body");
    bench.Sim("hand l valid off");
    game.Until("the left hand to be lost", [&] { return Has(core::JsonString(bench.Heard(), "arms"), " lost "); });
    Check(sent("arms", kLeft + 1, 0.35 - neutral[0]), "the right hand is still sent");
    bench.Sim("hand l valid on");
    game.Until("the left hand to be back", [&] { return !Has(core::JsonString(bench.Heard(), "arms"), "lost"); });

    bench.Sim("head pose 0.05 1.65 -0.1 20 0 0");
    game.Until("the head to turn", [&] { return line("head").size() == 10 && std::abs(line("head")[4]) > 0.1; });
    const auto head = line("head");  // before the picture: it stops the headset for a moment, and the game centres anew after that
    const auto sim_head = Shot(bench, "head");
    const auto quaternion = Array(sim_head.record, "quat"), position = Array(sim_head.record, "pos");
    Check(quaternion.size() == 4 && position.size() == 3, "the compositor says where the head is");
    const auto both = [](double sent_to_game, double in_simulator) { return std::to_string(sent_to_game) + " in the game, " + std::to_string(in_simulator) + " in the simulator"; };
    for (unsigned i = 0; i < 4; ++i) {
        Check(Close(head[3 + i], quaternion[i], 0.002), "the head turns as the simulator's head does: " + both(head[3 + i], quaternion[i]));
    }
    for (unsigned i = 0; i < 3; ++i) {
        Check(Close(head[7 + i], position[i] - neutral[i], 0.002), "the head moves as the simulator's head does: " + both(head[7 + i], position[i] - neutral[i]));
    }

    // While the head turns, each picture reaches the headset with the head it was drawn with: the game names that head,
    // so it is exact, also when two heads share a tick of the 16 ms clock. The game holds its last picture, and the head
    // that the headset is told must be the one the picture was drawn with, not the one of its time.
    const auto yaw = [](const std::vector<double>& q, std::size_t at) {
        return std::atan2(2 * (q[at + 3] * q[at + 1] + q[at] * q[at + 2]), 1 - 2 * (q[at] * q[at] + q[at + 1] * q[at + 1])) * 180 / std::numbers::pi;
    };
    const auto guessed = Number(bench.Status(), "heads_guessed");
    for (unsigned turn = 0; turn < 3; ++turn) {
        bench.Sim("head pose 0 1.7 0 0 0 0");  // a shot stops the headset, and the game centres anew: measure where
        const auto still = GetTickCount64();
        game.Until("a head sent after it stood still", [&] { return line("head").size() == 10 && line("head")[1] > still + 150; });
        const double ahead = -yaw(line("head"), 3);  // the neutral view's own turn, with the head at 0
        bench.Sim("head orbit 90 700");  // over before the next turn: a new pose does not stop it
        Sleep(400);
        const auto repeated = Number(bench.Status(), "frames_repeated");
        Check(Has(game.Ask("pictures hold"), "\"ok\": true"), "the game holds its last picture");
        Sleep(200);
        // With no new pair, the image drawn last is shown again: none is taken from the swapchain or given back.
        Check(Number(bench.Status(), "frames_repeated") >= repeated + 5, "frames with no new pair repeat the last image: " + bench.Status());
        const auto shown = bench.Heard();
        const auto drawn = Numbers(core::JsonString(shown, "shown_rotation"));
        const auto turning = Shot(bench, "turning-" + std::to_string(turn));
        const auto told = Array(turning.record, "orientation");
        Check(Number(turning.record, "releasedImageIndex") == Number(Shot(bench, "still-" + std::to_string(turn)).record, "releasedImageIndex"),
              "and the headset is given the same image twice");
        Check(Number(shown, "shown_head") > 0 && drawn.size() >= 4 && told.size() == 4, "the last picture names its head: " + shown);
        Check(std::abs(ahead + yaw(drawn, 0) - yaw(told, 0)) < 0.05,
              "the headset is told the head the picture was drawn with: " + both(ahead + yaw(drawn, 0), yaw(told, 0)));
        Check(Has(game.Ask("pictures go"), "\"ok\": true"), "the game shows its pictures again");
        Sleep(300);
        bench.WaitEyes();
    }
    const auto turned = bench.Status();
    Check(Number(turned, "heads_named") > 0 && Number(turned, "heads_guessed") == guessed,
          "every pair while the head turned named its head: " + turned);

    // What the session costs the game's thread that presents, for each picture it takes: the copy into the ring.
    const auto cost = [&](const char* what) {
        const auto from = bench.Heard();
        Sleep(2000);
        const auto to = bench.Heard();
        const double shown = static_cast<double>(Number(to, "shown") - Number(from, "shown"));
        std::printf("%s: %.0f pictures in 2 s, %.1f us of the game's thread each\n", what, shown,
                    static_cast<double>(Number(to, "show_us") - Number(from, "show_us")) / std::max(shown, 1.0));
    };
    cost("every picture");
    // A game slower than the headset, as the real one is: the frames with no new pair show the image drawn last.
    Check(Has(game.Ask("pictures every 3"), "\"ok\": true"), "the game shows a third of its pictures");
    Sleep(500);
    const auto slow = bench.Status();
    Sleep(2000);
    const auto after = bench.Status();
    const double frames = static_cast<double>(Number(after, "frames") - Number(slow, "frames"));
    const double pairs = static_cast<double>(Number(after, "pairs") - Number(slow, "pairs"));
    const double repeated = static_cast<double>(Number(after, "frames_repeated") - Number(slow, "frames_repeated"));
    std::printf("slower game: %.0f pairs and %.0f frames in 2 s, %.0f%% of the frames repeat the last image\n", pairs, frames,
                100 * repeated / std::max(frames, 1.0));
    Check(frames > 0 && repeated >= frames - pairs - 2 && repeated <= frames - pairs / 2,
          "every frame without a new pair, and no other, repeats the last image: " + after);
    Check(Has(game.Ask("pictures every 1"), "\"ok\": true"), "the game shows every picture again");

    game.state().pause_pad = true;
    game.Until("a gap in stick polling", [&] { return game.state().paused.load(); });
    bench.Sim("stick l 0 0.8");
    // 'heard' records the XR command. The game consumes it on its next XInput poll.
    // Force the two observations apart so a quick sender cannot hide a stale game sample.
    const auto prior_axes = game.state().pad_axes.load();
    game.Until("the stick command to arrive", [&] {
        const auto sent_pad = line("pad");
        return sent_pad.size() >= 6 && sent_pad[3] > 20000;
    });
    const auto sent_stick = line("pad");
    game.state().pause_pad = false;
    game.Until("the game to sample the stick", [&] { return game.state().pad_axes.load() != prior_axes; });
    const auto axes = std::bit_cast<std::array<SHORT, 4>>(game.state().pad_axes.load());
    // In the world 85 % of the travel is all of it (src/xr/pad_sample.cpp), so 0.8 reaches the game as 0.8 / 0.85.
    Check(sent_stick.size() >= 6 && sent_stick[2] == 0 && Close(sent_stick[3], 30840, 8) &&
              Close(axes[1], 30840, 8) && axes[0] == 0,
          "the left stick pushed forward is read by the game as the controller's, scaled to full at 85 %");
    bench.Sim("click r down\ntrigger l 1");  // in the world the right stick's click is the game's A, the jump
    game.Until("the button to arrive", [&] { return line("pad").size() == 9 && line("pad")[6] == 0x1000 && game.state().chord; });
    Check(line("pad")[7] == 255 && line("pad")[8] == 0, "the right stick's click reaches the game as A, and the left trigger as the controller's");
    bench.Sim("input clear");
    game.Until("the controls to let go", [&] { return !game.state().chord && game.state().pad_axes == 0; });

    // What the runtime was told to do with the vibration of a hand.
    const auto haptic = [](const std::string& state, const char* hand) {
        const auto at = state.find(std::string("\"haptic") + hand + "\":");
        return at == std::string::npos ? std::string{} : state.substr(at, state.find('}', at) - at);
    };
    const auto felt = [&](const char* hand, const char* what) { return Has(haptic(bench.State(), hand), what); };
    const auto ticks = [&](std::uint64_t left, std::uint64_t right) {
        return felt("L", ("\"applied\": " + std::to_string(left) + ",").c_str()) && felt("R", ("\"applied\": " + std::to_string(right) + ",").c_str());
    };

    // The left hand beside its ear goes on walking with its stick, and its Grip there is for the game's interface and never reaches
    // the game. The right one presses the D-pad with its stick and turns nothing. The hand feels a tick when it comes, a click for
    // the direction or the interface and a softer tick when it goes, once each. Only the game itself can show the interface.
    const auto buttons = [&] { return game.state().pad_buttons.load(); };
    const auto dpad = [&] { return buttons() & 15u; };
    const auto tick = [&](std::uint64_t left, std::uint64_t right, const char* hand, const char* amplitude, const char* ms) {
        return ticks(left, right) && felt(hand, (std::string("\"amplitude\": ") + amplitude).c_str()) &&
               felt(hand, (std::string("\"durationMs\": ") + ms).c_str());
    };
    bench.Sim("head pose 0 1.7 0 0 0 0\nhand l grip pose -0.14 1.66 0.07 0 0 0");
    game.Until("a tick in the hand that came to the left ear", [&] { return tick(1, 0, "L", "0.3000", "25.0"); });
    Sleep(300);
    bench.Sim("grip l 1\nstick l 0 1");
    game.Until("the walk with Grip held at the left ear", [&] { return game.state().pad_axes != 0; });
    game.Until("a click as the game's interface is asked for", [&] { return tick(2, 0, "L", "0.3500", "15.0"); });
    Sleep(300);
    Check(buttons() == 0 && line("arms").size() == kRight + 10 && line("arms")[kLeft + 8] == 0 && ticks(2, 0),
          "at the left ear the stick presses no D-pad, and the game sees no Grip and an open hand");
    bench.Sim("input clear\nhand l grip pose -0.17 1.5 -0.42 0 70 0");
    game.Until("a softer tick in the hand that left", [&] { return tick(3, 0, "L", "0.1500", "20.0"); });
    bench.Sim("grip l 1");
    game.Until("the closed hand to reach the game away from the ear", [&] { return line("arms").size() == kRight + 10 && line("arms")[kLeft + 8] > .9; });
    bench.Sim("input clear\nhand r grip pose 0.14 1.66 0.07 0 0 0");
    game.Until("a tick in the hand that came to the right ear", [&] { return tick(3, 1, "R", "0.3000", "25.0"); });
    Sleep(300);
    bench.Sim("stick r 0 1");
    game.Until("the D-pad to arrive", [&] { return dpad() == static_cast<unsigned>(core::kPadUp); });
    Check(game.state().pad_axes == 0 && line("pad").size() == 9 && line("pad")[3] == 0,
          "a stick at the right ear is read by the game as the D-pad's up and moves nothing");
    game.Until("a click for the direction", [&] { return tick(3, 2, "R", "0.3500", "15.0"); });
    Sleep(300);
    Check(ticks(3, 2), "none more while the hand stays and the direction is held: " + bench.State());
    bench.Sim("hand r grip pose 0.35 1.45 -0.5 0 0 0");
    game.Until("the D-pad to let go", [&] { return dpad() == 0; });
    game.Until("a softer tick in the right hand that left", [&] { return tick(3, 3, "R", "0.1500", "20.0"); });
    Sleep(300);
    Check(game.state().pad_axes == 0 && dpad() == 0, "a stick that was pressing does nothing when the hand leaves the ear");
    bench.Sim("input clear\nstick l 0 1");
    game.Until("the walk to come back", [&] { return game.state().pad_axes != 0 && dpad() == 0; });
    bench.Sim("input clear");
    game.Until("the controls to let go again", [&] { return game.state().pad_axes == 0; });

    // What the game asks of a motor of its gamepad is felt in the hand of that side, for as long as it asks and the hand is there.
    const auto both_feel = [&](const char* what) { return felt("L", what) && felt("R", what); };
    Check(ticks(3, 3), "nothing else vibrated so far: " + bench.State());

    // What a hand does with cargo is felt in that hand, once: firm when it takes a piece, twice when it stows one.
    Check(Has(game.Ask("cargo taken"), "\"ok\": true"), "the right hand takes a piece");
    game.Until("a firm tick in the right hand", [&] {
        return felt("R", "\"applied\": 4,") && felt("R", "\"amplitude\": 0.6000") && felt("R", "\"durationMs\": 30.0");
    });
    Check(Has(game.Ask("cargo stowed"), "\"ok\": true"), "and stows it on the back");
    game.Until("two ticks in the right hand", [&] { return felt("R", "\"applied\": 6,") && felt("R", "\"amplitude\": 0.4500"); });
    Sleep(300);
    Check(ticks(3, 6), "and no more, nor in the other hand: " + bench.State());
    Check(Has(game.Ask("motors both"), "\"ok\": true"), "the game turns on both motors");
    game.Until("both hands to vibrate", [&] { return both_feel("\"on\": true") && both_feel("\"amplitude\": 1.0000"); });
    // The strength that the player sets on the panel scales it: half the strength is half the amplitude.
    Check(Has(game.Ask("panel set vibration_percent 50"), "\"ok\": true"), "the player halves the vibration");
    game.Until("both hands to vibrate at half", [&] { return both_feel("\"on\": true") && both_feel("\"amplitude\": 0.5000"); });
    Check(Has(game.Ask("panel set vibration_percent 100"), "\"ok\": true"), "and sets it back");
    game.Until("both hands to vibrate in full again", [&] { return both_feel("\"amplitude\": 1.0000"); });
    // The game was started with the mouse, and with the keyboard or the mouse last it asks nothing of its motors: while VR is
    // on the gamepad is held, so a touch of the mouse never stills the hands.
    const auto before_mouse = bench.State();
    Check(Has(game.Ask("mouse"), "\"ok\": true"), "the mouse moves");
    game.Until("the game to read the mouse", [&] { return Has(game.Ask("devices"), "\"mouse\": false"); });
    const auto devices = game.Ask("devices");
    Check(Has(devices, "\"lock\": 2") && Has(devices, "\"last\": 2") && Has(devices, "\"muted\": false"),
          "the gamepad stays the last device while VR is on: " + devices);
    Sleep(200);
    // The wait outlasts a motor pulse. Check both hands in the same sample and catch a stop followed by a restart.
    const auto after_mouse = bench.State();
    const auto continued = [&](const char* hand) {
        const auto was = haptic(before_mouse, hand), now = haptic(after_mouse, hand);
        return Has(was, "\"on\": true") && Has(now, "\"on\": true") && Number(now, "applied") > Number(was, "applied") &&
               Number(now, "stopped") == Number(was, "stopped");
    };
    Check(continued("L") && continued("R"), "both hands renew their pulses without a stop: " + after_mouse);
    bench.Sim("hand l valid off");
    game.Until("the lost hand to be still", [&] { return felt("L", "\"on\": false") && felt("R", "\"on\": true"); });
    bench.Sim("hand l valid on");
    game.Until("the hand that is back to vibrate", [&] { return both_feel("\"on\": true"); });
    Check(Has(game.Ask("motors right"), "\"ok\": true"), "the game goes on with the right motor alone");
    game.Until("only the right hand to vibrate", [&] { return felt("L", "\"on\": false") && felt("R", "\"on\": true"); });
    Check(Has(game.Ask("motors off"), "\"ok\": true"), "the game lets go");
    game.Until("both hands to be still", [&] { return both_feel("\"on\": false"); });

    // The game's thread never waits for the mod: the longest `Show` of three hundred frames in a row, and of the first ones.
    const auto first = Number(bench.Heard(), "longest_us");
    Check(Has(game.Ask("longest reset"), "\"ok\": true"), "start measuring the game's wait");
    const auto from = Number(bench.Heard(), "shown");
    Hear(bench, "three hundred more pictures", [&](const std::string& now) { return Number(now, "shown") >= from + 300; });
    const auto longest = Number(bench.Heard(), "longest_us");
    std::printf("the game's thread waited at most %.2f ms for the mod in three hundred frames (%.2f ms in the first ones)\n",
                static_cast<double>(longest) / 1000, static_cast<double>(first) / 1000);
    Check(longest < 20000 * kPatience, "less than a frame of the game");

    Check(Has(bench.Heard(), "\"first_person\": true"), "the game is in first person while the eyes are up");
    const auto stops = Number(bench.State().substr(bench.State().find("\"hapticR\"")), "stopped");
    game.Ask("motors both");
    game.Until("both hands to vibrate to the end", [&] { return both_feel("\"on\": true"); });
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(Has(bench.Heard(), "\"first_person\": false"), "and gives first person back");
    game.Until("both hands to be told to stop before the session ends", [&] {
        const auto state = bench.State();
        return both_feel("\"on\": false") && Number(state.substr(state.find("\"hapticR\"")), "stopped") == stops + 1;
    });
    game.Until("the player to choose the device again", [&] { return Has(game.Ask("devices"), "\"lock\": 0"); });
    game.Ask("mouse");
    game.Until("the mouse to be the last device without VR", [&] { return Has(game.Ask("devices"), "\"last\": 1"); });
    Check(sim::StateNumber(bench.lab().run, "framesDiscarded") == 0, "the simulator did not discard a frame");
    Check(game.Close() == 0, "the stand-in exits cleanly");
}

// What the stand-in holds of the machine, as another process: what a version that is gone must not leave behind.
struct Used {
    std::size_t memory = 0, handles = 0, threads = 0;
    std::set<std::string> modules;
};

Used Count(DWORD pid) {
    const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    Check(process != nullptr, "the stand-in can be counted");
    Used used;
    PROCESS_MEMORY_COUNTERS_EX memory{sizeof memory};
    GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
    used.memory = memory.PrivateUsage;
    DWORD handles = 0;
    GetProcessHandleCount(process, &handles);
    used.handles = handles;
    HMODULE modules[2048];
    DWORD bytes = 0;
    EnumProcessModules(process, modules, sizeof modules, &bytes);
    for (DWORD i = 0; i < bytes / sizeof(HMODULE); ++i) {
        char file[MAX_PATH]{};
        GetModuleFileNameExA(process, modules[i], file, MAX_PATH);
        used.modules.insert(file);
    }
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{sizeof entry};
    for (BOOL more = Thread32First(list, &entry); more; more = Thread32Next(list, &entry)) used.threads += entry.th32OwnerProcessID == pid;
    CloseHandle(list);
    CloseHandle(process);
    return used;
}

void Swaps(const fs::path& stand_in, const fs::path& mod, unsigned swaps) {
    Bench bench(stand_in, mod, 400);
    auto& game = bench.game();
    bool reused = false;
    for (int i = 0; i < 32; ++i) {
        const auto count = Number(game.Ask("worker calls"), "count");
        Check(count >= 1, "the command worker answered");
        if (count > 1) reused = true;
    }
    Check(reused, "serial status requests should reuse a worker across connections");
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    std::vector<double> seconds;
    std::vector<std::size_t> memory;  // KiB, every ten versions
    Used settled;
    for (unsigned version = 2; version < 2 + swaps; ++version) {
        const auto changed = std::chrono::steady_clock::now();
        bench.Touch();
        game.Until("the next version", [&] { return bench.Version() == version; });
        bench.WaitEyes(1);
        seconds.push_back(RunningGame::Since(changed));
        const auto status = bench.Status();
        Check(Has(status, "\"on\": true") && Number(status, "frames") > 0, "the eyes are back with new frames in version " + std::to_string(version));
        if (version == 11) settled = Count(game.pid());
        if (version % 10 == 1) memory.push_back(Count(game.pid()).memory / 1024);
    }
    std::sort(seconds.begin(), seconds.end());
    std::printf("from the new DLL to the first frame the eyes got, %u times: median %.2f s, worst %.2f s\n", swaps,
                seconds[seconds.size() / 2], seconds.back());
    std::printf("memory every ten versions, KiB:");
    for (const auto kib : memory) std::printf(" %zu", kib);
    std::printf("\n");
    const auto used = Count(game.pid());
    std::printf("after ten: %zu KiB, %zu handles, %zu threads, %zu DLLs; after %u: %zu KiB, %zu handles, %zu threads, %zu DLLs\n",
                settled.memory / 1024, settled.handles, settled.threads, settled.modules.size(), swaps, used.memory / 1024,
                used.handles, used.threads, used.modules.size());
    // The copy of the version that runs is the one DLL that differs, and there is only one of them.
    const auto copies = [](const Used& now) {
        return std::count_if(now.modules.begin(), now.modules.end(), [](const std::string& file) { return file.find("\\mod-") != std::string::npos; });
    };
    Check(used.modules.size() == settled.modules.size() && copies(used) == 1 && copies(settled) == 1,
          "every version that went has left its DLL, and only the one that runs is loaded");
    // The simulator itself keeps two handles of each session, a log and an event, even with nothing of ours (seen with its
    // runtime and a session alone); more than that for each version is ours. The memory moves by tens of MiB with the
    // graphics driver, up and down, so the first three samples are compared with the last three.
    Check(used.handles <= settled.handles + (swaps - 10) * 21 / 10 + 5, "no handle was left behind by a version, besides the simulator's two");
    Check(used.threads <= settled.threads + 8, "no thread was left behind by a version");
    const auto middle = [&](std::size_t from) {  // of three samples
        std::array<std::size_t, 3> three{memory[from], memory[from + 1], memory[from + 2]};
        std::sort(three.begin(), three.end());
        return three[1];
    };
#ifdef __SANITIZE_ADDRESS__
    constexpr std::size_t kHeldKiB = 256u << 10;  // AddressSanitizer keeps what was freed, up to 256 MiB, before it uses it again
#else
    constexpr std::size_t kHeldKiB = 0;
#endif
    // Only a long run tells a small leak from that.
    Check(memory.size() < 6 || middle(memory.size() - 3) < middle(0) + (64u << 10) + kHeldKiB,
          "the memory is where it was after ten, give or take 64 MiB");
    Check(seconds[seconds.size() / 2] < 2.0 * kPatience, "half of the versions had both eyes back in less than two seconds");
    Check(sim::StateNumber(bench.lab().run, "framesDiscarded") == 0, "the simulator did not discard a frame");
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(game.Close() == 0, "the stand-in exits cleanly");
}

void Faults(const fs::path& stand_in, const fs::path& mod, const fs::path& refuses) {
    Bench bench(stand_in, mod);
    auto& game = bench.game();
    const auto log = [&] { return sim::ReadShared(bench.lab().run / "ds2vr" / "ds2vr.log"); };
    const auto running = [&] { return Has(game.Ask("status"), "\"running\": true"); };
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();

    // A fault in the session's own thread: the mod is off and the game goes on, and the next version brings the eyes back.
    Check(Has(game.Ask("fault"), "\"ok\": true"), "make the session's thread fault");
    game.Until("the mod to be off", [&] { return !running(); });
    Check(Has(game.Ask("status"), "\"faults\": 1,") && Has(log(), "the mod faulted and is off; the game goes on"), "the host says what happened");
    const auto turns = game.state().turns.load();
    game.Until("the game to go on", [&] { return game.state().turns.load() > turns + 30; });
    Check(game.alive() && sim::StateNumber(bench.lab().run, "framesDiscarded") == 0, "without the mod the game goes on, and the simulator lost no frame");
    bench.Touch();
    game.Until("the next version", [&] { return running() && bench.Version() == 2; });
    bench.WaitEyes(1);
    Check(Has(bench.Heard(), "\"first_person\": true"), "the next version has both eyes and first person: " + bench.Status());

    // A version that does not start, while VR is on: the one before comes back, with VR.
    const auto ended = Number(bench.Heard(), "leases_ended");
    bench.Build(refuses);
    game.Until("the host to bring the version back", [&] { return Has(log(), "version 3 did not start: it does not want to; version 2 is back"); });
    bench.WaitEyes(1);
    Check(bench.Version() == 2 && Number(bench.Heard(), "leases_ended") > ended, "the version before runs again with a session of its own");
    bench.Build(mod);
    game.Until("a good version after it", [&] { return bench.Version() == 4; });
    bench.WaitEyes(1);

    // The game stops showing pictures: the headset goes on with the last one, and everything that is asked still ends.
    game.state().presentation_pause = true;
    game.Until("the game to stop", [&] { return game.state().presentation_paused.load(); });
    const auto frames = Number(bench.Status(), "frames"), pictures = Number(bench.Status(), "pictures");
    Sleep(300);
    game.Until("the headset to go on", [&] { return Number(bench.Status(), "frames") > frames + 20; });
    Check(Has(bench.Status(), "\"state\": \"eyes\"") && Number(bench.Status(), "pictures") <= pictures + 1, "it shows the last picture of the game");
    bench.Touch();
    game.Until("a version while the game shows nothing", [&] { return bench.Version() == 5; });
    game.state().presentation_pause = false;
    bench.WaitEyes(1);
    game.state().presentation_pause = true;
    game.Until("the game to stop again", [&] { return game.state().presentation_paused.load(); });
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when the game shows nothing");
    game.state().presentation_pause = false;

    // On and off again and again, the first times before anything is up, while the game shows a picture every few milliseconds.
    for (unsigned turn = 0; turn < 8; ++turn) {
        Check(Has(game.Ask("vr on"), "\"ok\": true"), "VR on, turn " + std::to_string(turn));
        if (turn >= 4) bench.WaitEyes(1);
        const auto stopped = game.Ask("vr off");
        Check(Has(stopped, "\"state\": \"off\""), "VR off, turn " + std::to_string(turn) + ": " + stopped.substr(0, 160));
    }

    // A session that ended by itself, as the runner's close signal ends it, leaves the game's pictures alone.
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "VR once more");
    bench.WaitEyes(1);
    std::ofstream(bench.lab().close) << "close\n";
    game.Until("the session to follow the runner's close signal", [&] { return bench.Failed(bench.Status()); });
    const auto taken = Number(bench.Status(), "pictures");
    Sleep(300);
    Check(Number(bench.Status(), "pictures") == taken, "the game's pictures are not copied for a session that is over");
    Check(sim::StateNumber(bench.lab().run, "framesDiscarded") == 0, "the simulator did not discard a frame");
    Check(game.Close() == 0, "the stand-in exits cleanly");
}

// What the headset is given in two seconds: the frames the session submitted, the pairs the game handed it and the frames that
// showed the image drawn last again, with the report that ends them.
struct TwoSeconds {
    double frames, pairs, repeated;
    std::string status;
};

TwoSeconds Watch(Bench& bench) {
    const auto before = bench.Status();
    // Count the stand-in's own presentations inside the status interval. A slower producer can hide missed pairs.
    const auto start = bench.game().state().presentations.load();
    Sleep(2000);
    const auto presentations = bench.game().state().presentations.load() - start;
    const auto after = bench.Status();
    const auto grew = [&](const char* key) { return static_cast<double>(Number(after, key) - Number(before, key)); };
    const auto pairs = grew("pairs");
    std::printf("stand-in: %llu presentations, %.0f pairs in 2 s\n", static_cast<unsigned long long>(presentations), pairs);
    Check(pairs > 20 && pairs >= static_cast<double>(presentations / 3) - 5,
          "the session receives over 20 pairs and misses at most five of the stand-in's pairs: " + after);
    Check(Has(after, "\"stereo_unique\"") && Has(after, "\"stereo_reused\"") &&
              Number(after,"display_period_ns")>0, "projection counts and the actual XR period are visible");
    const auto fresh = grew("stereo_unique"), reused = grew("stereo_reused");
    Check(Has(after, "\"present_gaps\"") && Has(after, "\"projection_gaps\"") && grew("interval_errors") == 0 &&
              grew("pair_intervals") > 0 && std::abs(grew("pair_intervals") - fresh) <= 2,
          "only new projected source IDs extend the interval series: " + after);
    Check(fresh>0 && std::abs(fresh+reused+grew("flat_or_fading")-grew("frames"))<=1,
          "a presented id is counted once even when the image is released again");
    Check(grew("xr_failures")==0 && grew("xr_empty")==0 && std::abs(reused-grew("frames_repeated"))<=1,
          "repeated projections are explicit without missed frame submissions");
    return {grew("frames"), pairs, grew("frames_repeated"), after};
}

// The OFXR layer counts each frame an app submits as a real one and makes up the ones between. With its module in the process
// the session submits a frame only for a new pair; without it, the last image again whenever the game drew none. The same game,
// which draws a picture in one frame of three and so is slower than the headset, first without the module and then with it:
// a file of the layer's name that the test has loaded before VR starts, with no code of OFXR in it.
void Layer(const fs::path& stand_in, const fs::path& mod, const fs::path& layer) {
    Bench bench(stand_in, mod);
    auto& game = bench.game();
    Check(Has(game.Ask("pictures every 3"), "\"ok\": true"), "the game shows a third of its pictures");
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    auto seen = Watch(bench);
    std::printf("without the layer: %.0f pairs, %.0f frames and %.0f repeated in 2 s\n", seen.pairs, seen.frames, seen.repeated);
    Check(Has(seen.status, "\"frame_generation\": false"), "no layer is in the stand-in: " + seen.status);
    Check(Has(seen.status, "\"own_pace\": \"the game's\""), "no frames are made in between, so Reflex stays the game's: " + seen.status);
    Check(Number(seen.status, "measured_pairs") > 0 && Number(seen.status, "present_to_copy_us") > 0,
          "the presentation-to-copy interval is measured for newly drawn pairs");
    Check(Number(seen.status, "pairs_after_wait") > 0 && Number(seen.status, "pairs_after_wait") <= Number(seen.status, "pairs"),
          "a pair arriving during the headset wait can replace a repeat before acquisition: " + seen.status);
    Check(seen.frames > seen.pairs + 20, "the headset shows more frames than the game draws pairs: " + seen.status);
    Check(seen.repeated >= seen.frames - seen.pairs - 2 && seen.repeated > 0, "every frame with no new pair shows the last image again: " + seen.status);
    Check(seen.frames - seen.repeated >= seen.pairs - 5, "the headset takes the new pairs between repeats: " + seen.status);
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");

    // The session asks once for each start, so the module is in the process before VR comes on again.
    Check(Has(game.Ask("layer load " + layer.string()), "\"ok\": true"), "the layer's module is loaded into the stand-in");
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR again");
    bench.WaitEyes();
    Sleep(500);  // the eyes' fade in is over: a frame whose light changes goes even with no new pair
    seen = Watch(bench);
    std::printf("with the layer: %.0f pairs, %.0f frames and %.0f repeated in 2 s\n", seen.pairs, seen.frames, seen.repeated);
    Check(Has(seen.status, "\"frame_generation\": true"), "the session says the layer is loaded: " + seen.status);
    Check(!Has(seen.status, "\"own_pace\": \"the game's\""), "with it Reflex is asked to rest: " + seen.status);
    Check(Number(seen.status, "pairs_after_wait") <= Number(seen.status, "stereo_unique"),
          "late selections still submit only one image per fresh pair");
    Check(Number(seen.status, "frames_repeated") == 0, "no frame showed the last image again: " + seen.status);
    // Without the layer the headset's frames are about three times the pairs here. A slow machine still lets a few frames of
    // a fade through, never the headset's rate.
    Check(seen.frames <= seen.pairs * 1.3 + 5 && seen.frames >= seen.pairs - 5,
          "the frames go on with the pairs, not at the headset's rate: " + seen.status);
    Check(Has(game.Ask("layer free"), "\"ok\": true"), "the layer's module is freed");
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(sim::StateNumber(bench.lab().run, "framesDiscarded") == 0, "the simulator did not discard a frame");
    Check(game.Close() == 0, "the stand-in exits cleanly");
}

// Unlike the module stand-in, a working generator must submit substantially more projection frames
// downstream than the mod gave it. Feed it faster than half refresh so xrWaitFrame has to pace us.
void Ofxr(const fs::path& stand_in, const fs::path& mod, int factor) {
    Check(factor == 2 || factor == 3, "a fixed OFXR multiplier");
    Bench bench(stand_in, mod, 110, true);
    auto& game = bench.game();
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "start VR with the OpenXR layer");
    bench.WaitEyes();
    const auto& run = bench.lab().run;
    const auto status = bench.Status();
    Check(Has(status, "\"frame_generation\": true"), "the loader brought in OFXR");
    Check(Number(status, "eye_width") == 1536 && Number(status, "eye_height") == 1728,
          "OFXR receives the Balanced resolution in each eye");
    // OFXR compiles its shaders asynchronously. While warming up, it forwards frames at 1x.
    for (int ready = 0, second = 0; ready < 8 && second < 55; ++second) {
        const auto input = Number(bench.Status(), "frames");
        const auto outputs = sim::StateNumber(run, "layeredFrames");
        Sleep(1000);
        const auto real = Number(bench.Status(), "frames") - input;
        const auto shown = sim::StateNumber(run, "layeredFrames") - outputs;
        ready = real && double(shown) > double(real) * 1.5 ? ready + 1 : 0;
    }
    const auto before = bench.Status();
    const auto discarded = sim::StateNumber(run, "framesDiscarded");
    const auto start = sim::StateNumber(run, "layeredFrames");
    Sleep(5000);
    const auto output = sim::StateNumber(run, "layeredFrames") - start;
    const auto drops = sim::StateNumber(run, "framesDiscarded") - discarded;
    const auto after = bench.Status();
    const auto delta = [&](const char* key) { return Number(after, key) - Number(before, key); };
    const auto fresh = delta("stereo_unique");
    const auto late = delta("pairs_after_wait");
    const double age = double(delta("present_to_copy_us")) / std::max(1.0, double(delta("measured_pairs"))) / 1000;
    std::printf("OFXR in 5 s: %llu pairs, %llu unique, %lld downstream, %llu after wait, %.2f ms to copy, %lld discards\n",
                delta("pairs"), fresh, output, late, age, drops);
    CheckPair(Shot(bench, "ofxr"), "OFXR stereo");
    CheckMotion(bench);
    Check(Has(game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(game.Close() == 0, "the stand-in exits cleanly");
    Check(fresh > 50 && delta("frames") == fresh && !delta("frames_repeated") && !delta("stereo_reused") &&
          !delta("xr_failures") && !delta("xr_empty"), "only new stereo frames go to OFXR");
    Check(output >= 425 && std::abs(double(output) - factor * double(fresh)) < 12,
          "the real layer sustains the selected multiplier near 90 Hz");
    Check(drops == 0, "no discarded frames during measurement");
    Check(late > 0, "OFXR receives pairs published during its frame wait");
}

void ConfirmedExit(const fs::path& stand_in, const fs::path& mod) {
    Bench bench(stand_in, mod);
    auto& game = bench.game();
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    Check(Has(game.Ask("leave world"), "\"ok\": true"), "open a menu before quitting");
    bench.WaitScreen();
    Hear(bench, "the camera to return before the confirmation", [](const auto& heard) {
        return Has(heard, "\"first_person\": false");
    });
    const auto first = Number(bench.Status(), "frames");
    game.Until("the open menu to remain live", [&] { return Number(bench.Status(), "frames") >= first + 12; });
    Check(Has(bench.Status(), "\"on\": true"), "an open menu is not an exit");
    Check(Has(game.Ask("game exit confirmed"), "\"ok\": true"), "the game has committed to exiting");
    game.state().presentation_end = true;
    game.Until("the app's quit signal to stop XR without another game picture", [&] {
        const auto state = bench.Status();
        return Has(state, "\"state\": \"off\"") && Has(state, "\"on\": false") &&
               Has(state, "\"first_person\": false") && !Number(state, "xr_failures");
    }, 3.0);
    const auto record = sim::ReadShared(bench.lab().run / "ds2vr" / "ds2vr.log");
    const auto screen = record.rfind("VR: showing native screen");
    const auto quit = record.rfind("VR: game loop exit posted");
    const auto gpu = record.rfind("VR: XR exit requested and GPU drained");
    const auto xr = record.rfind("VR: XR objects released");
    const auto pictures = record.rfind("VR: pictures released");
    Check(screen < quit && quit < gpu && gpu < xr && xr < pictures && pictures < record.size(),
          "the exit record distinguishes the last screen, XR shutdown and resource retirement");
    Check(game.Close() == 0, "a confirmed in-game exit returns cleanly");
}

void ProcessExit(const fs::path& stand_in, const fs::path& mod, bool leave_world) {
    Bench bench(stand_in, mod);
    auto& game = bench.game();
    Check(Has(game.Ask("vr on"), "\"ok\": true"), "ask for VR");
    bench.WaitEyes();
    Check(Has(bench.Status(), "\"on\": true"), "VR is active when the process exits");
    if (leave_world) {
        Check(Has(game.Ask("leave world"), "\"ok\": true"), "return to the menu with VR active");
        bench.WaitScreen();
        Hear(bench, "the camera to go back to the game", [](const auto& heard) { return Has(heard, "\"first_person\": false"); });
        Check(Number(game.Ask("present"), "chain") != 0, "there was a live display before exit");
        game.state().presentation_end = true;
        game.Until("the display to close", [&] { return game.state().presentation_ended.load(); });
        game.Until("the host to release the closed display while XR still runs", [&] {
            return Has(game.Ask("present"), "\"chains\": []");
        }, 2.0);
        Check(Has(bench.Status(), "\"state\": \"screen\""), "keep the actual menu until the process leaves");
    }
    const auto name = fakegame::StateName(game.pid()) + L"-vr-detach";
    const HANDLE witness = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    Check(witness != nullptr, "create the process exit witness");
    Check(Has(game.Ask("exit witness"), "\"ok\": true"), "observe cleanup callbacks after exit starts");
    const auto code = game.Close();
    const auto signal = WaitForSingleObject(witness, 0);
    CloseHandle(witness);
    Check(code == 0, "stand-in exits with VR active, got " + std::to_string(code));
    Check(signal == WAIT_TIMEOUT, "process detach must not call the session's normal VR cleanup");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 5 || argc == 6, "pass the stand-in, the mod, the mod that does not start, the case and for layer the layer's module");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const std::wstring name = argv[4];
    if (name == L"eyes") Eyes(argv[1], argv[2]);
    else if (name == L"ofxr" && argc == 6) Ofxr(argv[1], argv[2], _wtoi(argv[5]));
    else if (name == L"faults") Faults(argv[1], argv[2], argv[3]);
    else if (name == L"process_exit") {
        ProcessExit(argv[1], argv[2], false);
        ProcessExit(argv[1], argv[2], true);
        ConfirmedExit(argv[1], argv[2]);
    }
    else if (name == L"layer" && argc == 6) Layer(argv[1], argv[2], argv[5]);
    else if (name == L"swaps") {
        wchar_t count[8]{};
        GetEnvironmentVariableW(L"DS2VR_SWAPS", count, 8);
        Swaps(argv[1], argv[2], (std::max)(30u, static_cast<unsigned>(_wtoi(count))));
    }
    else Fail("no such case");
    return 0;
}
