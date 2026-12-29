// What the cases of vr_eyes_test.cpp share: the stand-in with the fixture mod over a simulator lab, and what the two eyes
// of the simulator must show of its pictures. Each backbuffer of the stand-in (--sbs-colors) holds the same frame number
// in both halves, in the colours of its first and last pixel: left half (index, low, high), right half (high, low, 255).
#pragma once

#include <charconv>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <vector>

#include "sim_lab.h"

namespace livetest {

// AddressSanitizer looks for faults in memory, and there these cases run beside others: a step may take this many times as long. Dev times them.
#ifdef __SANITIZE_ADDRESS__
inline constexpr double kPatience = 4;
#else
inline constexpr double kPatience = 1;
#endif

inline double Double(const std::string& text, const std::string& key) {
    const auto token = "\"" + key + "\": ";
    const auto at = text.find(token);
    double value = std::numeric_limits<double>::quiet_NaN();
    if (at != std::string::npos) std::from_chars(text.data() + at + token.size(), text.data() + text.size(), value);
    return value;
}

// The numbers of a list in the simulator's JSON: "key": [1, 2, 3]
inline std::vector<double> Array(const std::string& text, const std::string& key);

// The words of a line, as numbers; the ones that are not numbers, such as "lost", are NaN.
inline std::vector<double> Numbers(const std::string& line) {
    std::vector<double> numbers;
    std::istringstream words(line);
    for (std::string word; words >> word;) {
        double value = std::numeric_limits<double>::quiet_NaN();
        std::from_chars(word.data(), word.data() + word.size(), value);
        numbers.push_back(value);
    }
    return numbers;
}

inline std::vector<double> Array(const std::string& text, const std::string& key) {
    const auto token = "\"" + key + "\": [";
    const auto at = text.find(token);
    if (at == std::string::npos) return {};
    auto numbers = text.substr(at + token.size(), text.find(']', at) - at - token.size());
    std::replace(numbers.begin(), numbers.end(), ',', ' ');
    return Numbers(numbers);
}

class Bench {
public:
    // `first` is the version the stand-in starts with. Both run for as long as the test needs.
    Bench(const fs::path& stand_in, const fs::path& first, int seconds = 110, bool motion = false) : lab_(Stage(sim::RunFolder())) {
        mod_ = lab_.run / "build" / "mod.dll";
        fs::create_directories(mod_.parent_path());
        fs::copy_file(first, mod_);
        game_ = std::make_unique<RunningGame>(stand_in, lab_.run, mod_,
                                              L"--presentation-fixture --sbs-colors --seconds " + std::to_wstring(seconds) +
                                              (motion ? L" --ofxr-motion" : L""));
        game_->Until("the stand-in's window", [&] { return game_->state().presentation_window.load() != 0; });
        game_->state().presentation_begin = true;
        game_->Until("the first version", [&] { return Version() == 1; });
        std::ofstream(lab_.active) << "{}\n";  // the runner's mark of an attended window: the session may open OpenXR
    }

    RunningGame& game() { return *game_; }
    const SimLab& lab() const { return lab_; }
    fs::path capture() const { return lab_.run / "capture"; }
    std::string Status() { return game_->Ask("vr status"); }
    std::string Heard() { return game_->Ask("heard"); }
    std::string State() const { return sim::ReadShared(lab_.run / "state.json"); }
    std::uint64_t Version() { return Number(game_->Ask("status"), "version"); }
    bool Failed(const std::string& status) const { return Has(status, "\"state\": \"failed\""); }

    // One batch of commands for the simulator, which has taken it when this returns.
    void Sim(const std::string& lines) {
        const auto before = Send(lab_.run, lines);
        game_->Until("the simulator to take the commands", [&] { return sim::StateNumber(lab_.run, "cmdSeq") > before; });
        Check(Has(State(), "\"lastCmdError\": \"\""), "the simulator took: " + lines);
    }

    // A new version as a build makes one: the file the host watches has a newer time.
    void Touch() { fs::last_write_time(mod_, fs::file_time_type::clock::now() + std::chrono::seconds(++builds_)); }
    // A new version that is another DLL. It takes the place of the file in one step, so the host never reads half of it.
    void Build(const fs::path& dll) {
        const auto next = mod_.parent_path() / "next.dll";
        fs::copy_file(dll, next, fs::copy_options::overwrite_existing);
        fs::last_write_time(next, fs::file_time_type::clock::now() + std::chrono::seconds(++builds_));
        for (int attempt = 0; attempt < 200 && !MoveFileExW(next.c_str(), mod_.c_str(), MOVEFILE_REPLACE_EXISTING); ++attempt) Sleep(5);
    }

    // The session shows `state`, and has shown at least `frames` of it since it began.
    void WaitState(const char* state, const char* what, unsigned frames) {
        game_->Until(what, [&] {
            const auto status = Status();
            if (Failed(status)) Fail(status);
            return Has(status, std::string("\"state\": \"") + state + "\"") && Number(status, "frames") >= frames;
        }, 60);
    }
    void WaitEyes(unsigned frames = 4) { WaitState("eyes", "both eyes drawn by the game", frames); }
    void WaitScreen(unsigned frames = 4) { WaitState("screen", "the game's picture on a screen", frames); }

private:
    SimLab lab_;
    fs::path mod_;
    std::unique_ptr<RunningGame> game_;
    unsigned builds_ = 0;
};

inline bool Near(sim::Pixel p, int red, int green, int blue, int tolerance = 5) {
    return std::abs(p.red - red) <= tolerance && std::abs(p.green - green) <= tolerance && std::abs(p.blue - blue) <= tolerance;
}
inline bool Near(sim::Pixel a, sim::Pixel b) { return Near(a, b.red, b.green, b.blue); }
inline bool FirstColour(sim::Pixel p) { return std::abs(p.red - 255) <= 5 || std::abs(p.red - 191) <= 5; }
// The frame number a left half and a right half carry.
inline unsigned LeftFrame(sim::Pixel p) { return p.blue * 256u + p.green; }
inline unsigned RightFrame(sim::Pixel p) { return p.red * 256u + p.green; }

// What the compositor made of one frame: both eyes, and the record of its layers.
struct Look {
    std::string record;
    std::optional<sim::Picture> left, right;
    bool projection() const { return Has(record, "\"type\": \"projection\""); }
    // The eyes' picture with nothing over it, and behind it at most its own soft continuation.
    bool uncovered() const {
        const auto count = Number(record, "layerCount");
        return projection() && (count == 1 || (count == 2 && record.find("\"type\": \"quad\"") < record.find("\"type\": \"projection\"")));
    }
};

inline Look Read(const fs::path& capture, const std::string& tag, std::string record) {
    return {std::move(record), sim::Picture(capture / (tag + "_left.png")), sim::Picture(capture / (tag + "_right.png"))};
}

// What the headset shows now. The compositor can skip a tick, and then there is nothing in the frame: try again.
inline Look Shot(Bench& bench, const std::string& name) {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        const auto tag = name + "-" + std::to_string(attempt);
        auto record = Capture(bench.game(), bench.lab().run, tag);
        if (Number(record, "layerCount") != 0) return Read(bench.capture(), tag, std::move(record));
    }
    Fail("the compositor showed nothing for " + name);
}

// The fixture draws a white block only on multiples of 16. A translated block between those
// positions in both eyes is evidence of interpolation. Neither a repeated frame nor a counter is enough.
inline void CheckMotion(Bench& bench) {
    const auto& run = bench.lab().run;
    constexpr unsigned bursts = 3;
    for (unsigned i = 0; i < bursts; ++i) {
        bench.Sim("capture size 640 720\ncapture tag motion" + std::to_string(i) + "\ncapture next 32");
        bench.game().Until("the OFXR burst", [&] { return sim::StateNumber(run, "captureFiniteOutstanding") == 0; });
    }
    const auto leading = [](const sim::Picture& eye) {
        if (eye.width() != 640 || eye.height() != 720) Fail("motion capture must match the inspection grid");
        for (int x = 32; x < 560; ++x) {
            if (eye.at(x, 490).green < 200) continue;
            if (eye.at(x - 3, 490).green < 80 && eye.at(x + 60, 490).green > 200 && eye.at(x + 84, 490).green < 80)
                return x;
        }
        return 0;
    };
    unsigned aligned = 0, between = 0, count = 0;
    for (const auto& item : fs::directory_iterator(bench.capture())) {
        const auto name = item.path().stem().string();
        if (item.path().extension() != ".json" || !name.starts_with("motion")) continue;
        ++count;
        const auto pair = Read(bench.capture(), name, sim::ReadShared(item.path()));
        if (!pair.projection()) continue;
        const int left = leading(*pair.left), right = leading(*pair.right);
        if (!left || !right || std::abs(left - right) > 2) continue;
        const auto offset = [](int x) { return std::min(x % 16, 16 - x % 16); };
        if (offset(left) <= 1 && offset(right) <= 1) ++aligned;
        if (offset(left) >= 3 && offset(right) >= 3) ++between;
    }
    Check(count == bursts * 32, "the full motion sequence reached the compositor");
    std::printf("Motion burst: %u on grid and %u between positions in both eyes out of %u\n", aligned, between, count);
    Check(aligned >= 2 && between >= 2, "both eyes show native and interpolated positions");
}

// Each eye has its own half of one picture, in its own colours, and nothing of the other: the left half's colour fills the
// left eye, the right half's the right eye, with the same frame number and the colours of the patches that the game drew.
inline unsigned CheckPair(const Look& look, const std::string& what) {
    Check(look.uncovered(), "both eyes get a projection layer: " + what);
    const auto &left = *look.left, &right = *look.right;
    const auto l = left.center(), r = right.center();
    Check(FirstColour(l) && r.blue >= 250 && LeftFrame(l) != 0 && LeftFrame(l) == RightFrame(r),
          "the left half is in the left eye and the right half in the right, from the same frame: " + what);
    constexpr std::pair<double, double> kPlaces[]{{0.08, 0.5}, {0.92, 0.5}, {0.5, 0.85}, {0.1, 0.92}, {0.9, 0.92}};
    for (const auto [x, y] : kPlaces) {
        Check(Near(left.at(static_cast<UINT>(left.width() * x), static_cast<UINT>(left.height() * y)), l) &&
              Near(right.at(static_cast<UINT>(right.width() * x), static_cast<UINT>(right.height() * y)), r),
              "nothing of the other half is in either eye: " + what);
    }
    Check(Near(left.at(left.width() / 2, left.height() / 4), 64, 121, 183) &&
          Near(right.at(right.width() / 2, right.height() / 4), 193, 95, 37), "the colours of the picture reach the eyes: " + what);
    return LeftFrame(l);
}

// One eye's view of a screen that holds the whole picture: where the picture is, and the colour at a place of it.
class Screen {
public:
    explicit Screen(const sim::Picture& eye) : eye_(eye) {
        const auto lit = [&](UINT x, UINT y) {
            const auto p = eye.at(x, y);
            return std::max({p.red, p.green, p.blue}) > 24;
        };
        UINT start = eye.width(), end = 0, top = eye.height(), bottom = 0;
        for (UINT x = 0; x < eye.width(); ++x) {
            if (!lit(x, eye.height() / 2)) continue;
            start = std::min(start, x);
            end = x;
        }
        for (UINT y = 0; y < eye.height() && end > start; ++y) {
            if (!lit((start + end) / 2, y)) continue;
            top = std::min(top, y);
            bottom = y;
        }
        left_ = start;
        width_ = end > start ? end - start : 0;
        top_ = top;
        height_ = bottom > top ? bottom - top : 0;
    }
    bool bounded() const { return width_ > 100 && height_ > 50 && width_ < eye_.width() - 40; }
    sim::Pixel at(double x, double y) const {
        return eye_.at(left_ + static_cast<UINT>(width_ * x), top_ + static_cast<UINT>(height_ * y));
    }

private:
    const sim::Picture& eye_;
    UINT left_ = 0, width_ = 0, top_ = 0, height_ = 0;
};

// The whole picture on a screen, and the same one before each eye: its left half and its right half side by side.
inline unsigned CheckScreen(const Look& look, const std::string& what, double row = 0.6) {
    Check(!look.projection() && Has(look.record, "\"type\": \"quad\"") && Number(look.record, "layerCount") == 1,
          "both eyes see a screen: " + what);
    unsigned frame = 0;
    for (const sim::Picture* eye : {&*look.left, &*look.right}) {
        const Screen screen(*eye);
        Check(screen.bounded(), "the screen is a bounded plane in the view: " + what);
        const auto l = screen.at(0.1, row), r = screen.at(0.9, row);
        Check(FirstColour(l) && r.blue >= 250 && LeftFrame(l) != 0 && LeftFrame(l) == RightFrame(r) &&
              (!frame || frame == LeftFrame(l)), "the whole picture is on it, of one frame: " + what);
        Check(Near(screen.at(0.25, 0.25), 64, 121, 183) && Near(screen.at(0.75, 0.25), 193, 95, 37),
              "the colours of the picture reach the screen: " + what);
        frame = LeftFrame(l);
    }
    return frame;
}

}  // namespace livetest
