#include "command.h"

#include <cmath>
#include <cstdlib>
#include <exception>
#include <future>
#include <optional>

#include "pair.h"
#include "png.h"
#include "same.h"
#include "turned.h"

namespace judge {
namespace {

constexpr const char* kUsage =
    "usage: judge pair LEFT RIGHT [--control LEFT RIGHT] [--previous LEFT RIGHT] [--lens L_LEFT L_RIGHT R_LEFT R_RIGHT]"
    " | judge same LEFT RIGHT [--control A B] | judge turned LEFT RIGHT --previous LEFT RIGHT --lens L_LEFT L_RIGHT R_LEFT"
    " R_RIGHT --yaw DEGREES [--up UP DOWN]; for pair, a control is a second pair, reported beside the first; for turned,"
    " DEGREES is how far the head turned to the left since the previous pair, and UP and DOWN the tangents of the half"
    " angles above and below;"
    " for same, A and B are the SAME eye at two moments, never a left and a right picture, which would hold the very"
    " difference looked for";

struct Files {
    std::wstring left, right;
};

struct Command {
    bool pair = false, turned = false;
    Files now;
    std::optional<Files> control, previous;
    std::optional<Lens> lens;
    std::optional<double> yaw;
    double up = 0, down = 0;
};

std::optional<double> Positive(const std::wstring& text) {
    wchar_t* end = nullptr;
    const double value = std::wcstod(text.c_str(), &end);
    if (text.empty() || *end || !std::isfinite(value) || value <= 0) return std::nullopt;
    return value;
}

std::optional<double> Finite(const std::wstring& text) {
    wchar_t* end = nullptr;
    const double value = std::wcstod(text.c_str(), &end);
    if (text.empty() || *end || !std::isfinite(value)) return std::nullopt;
    return value;
}

// Nullopt when the words do not make a command.
std::optional<Command> Parse(const std::vector<std::wstring>& args) {
    if (args.size() < 3 || (args[0] != L"pair" && args[0] != L"same" && args[0] != L"turned")) return std::nullopt;
    Command command;
    command.pair = args[0] == L"pair";
    command.turned = args[0] == L"turned";
    const bool views = command.pair || command.turned;
    command.now = {args[1], args[2]};
    for (std::size_t i = 3; i < args.size();) {
        const std::wstring& option = args[i];
        if (option == L"--control" && i + 2 < args.size()) {
            command.control = Files{args[i + 1], args[i + 2]};
            i += 3;
        } else if (views && option == L"--previous" && i + 2 < args.size()) {
            command.previous = Files{args[i + 1], args[i + 2]};
            i += 3;
        } else if (views && option == L"--lens" && i + 4 < args.size()) {
            const auto a = Positive(args[i + 1]), b = Positive(args[i + 2]), c = Positive(args[i + 3]), d = Positive(args[i + 4]);
            if (!a || !b || !c || !d) return std::nullopt;
            command.lens = Lens{*a, *b, *c, *d};
            i += 5;
        } else if (command.turned && option == L"--yaw" && i + 1 < args.size()) {
            command.yaw = Finite(args[i + 1]);
            if (!command.yaw) return std::nullopt;
            i += 2;
        } else if (command.turned && option == L"--up" && i + 2 < args.size()) {
            const auto up = Positive(args[i + 1]), down = Positive(args[i + 2]);
            if (!up || !down) return std::nullopt;
            command.up = *up, command.down = *down;
            i += 3;
        } else {
            return std::nullopt;
        }
    }
    if (command.turned && (command.control || !command.previous || !command.lens || !command.yaw)) return std::nullopt;
    return command;
}

struct Loaded {
    Eyes eyes;
    std::string why;  // when it could not be read
    bool ok = false;
};

// The two files of a pair decode side by side: decoding is most of the time.
Loaded Load(const Files& files) {
    Loaded out;
    std::string right_why;
    auto right = std::async(std::launch::async, [&] { return LoadPicture(files.right, out.eyes.right, right_why); });
    const bool left = LoadPicture(files.left, out.eyes.left, out.why);
    out.ok = right.get() && left;
    if (left && !out.ok) out.why = right_why;
    return out;
}

Verdict Decide(const std::vector<std::wstring>& args) {
    const std::optional<Command> command = Parse(args);
    if (!command) return Unknown(kUsage);
    Loaded now = Load(command->now), control, previous;
    if (now.ok && command->control) control = Load(*command->control);
    if (now.ok && command->previous) previous = Load(*command->previous);
    if (!now.ok) return Unknown(now.why);
    if (command->control && !control.ok) return Unknown(control.why);
    if (command->previous && !previous.ok) return Unknown(previous.why);
    const Eyes* control_eyes = command->control ? &control.eyes : nullptr;
    if (command->turned) return JudgeTurn({&now.eyes, &previous.eyes, *command->lens, *command->yaw, command->up, command->down});
    if (!command->pair) return JudgeSame({&now.eyes, control_eyes});
    return JudgePair({&now.eyes, control_eyes, command->previous ? &previous.eyes : nullptr, command->lens});
}

}  // namespace

int Run(const std::vector<std::wstring>& args, std::string& line) {
    // Whatever goes wrong inside is still "could not tell": an agent reads the exit codes 0, 1 and 2 and nothing else.
    Verdict verdict;
    try {
        verdict = Decide(args);
    } catch (const std::exception& error) {
        verdict = Unknown(std::string("the judge itself failed: ") + error.what());
    }
    line = verdict.Line();
    return verdict.ExitCode();
}

}  // namespace judge
