// What the judge's tests share: a check that stops at the first failure, and the way to read an answer.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "pair.h"
#include "same.h"
#include "synthetic.h"

namespace judge::test {

// A test that fails does not stop the others: one run shows everything a change broke.
inline int& Failures() {
    static int failures = 0;
    return failures;
}

inline void Check(bool ok, const std::string& what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++Failures();
}

inline bool Says(const Verdict& verdict, std::string_view words) { return verdict.why.find(words) != std::string::npos; }

// The first number written after "key": in the metrics, or NaN.
inline double Metric(const Verdict& verdict, const std::string& key) {
    const std::string text = verdict.metrics.str();
    const std::size_t at = text.find("\"" + key + "\": ");
    return at == std::string::npos ? std::nan("") : std::strtod(text.c_str() + at + key.size() + 4, nullptr);
}

inline bool Near(double value, double wanted, double tolerance) { return std::fabs(value - wanted) <= tolerance; }

inline const char* Word(Outcome outcome) {
    return outcome == Outcome::Passed ? "passed" : outcome == Outcome::Failed ? "failed" : "unknown";
}

// "what: the verdict" as a test line, so a failure shows the answer it got.
inline void Expect(Outcome outcome, const Verdict& verdict, const std::string& what, std::string_view words = {}) {
    Check(verdict.outcome == outcome && Says(verdict, words),
          what + " -> " + Word(outcome) + (words.empty() ? "" : " \"" + std::string(words) + "\"") +
              (verdict.outcome == outcome && Says(verdict, words) ? "" : ", got " + verdict.Line()));
}

inline Verdict Pair(const Eyes& eyes, std::optional<Lens> lens = std::nullopt, const Eyes* previous = nullptr,
                    const Eyes* control = nullptr) {
    return JudgePair({&eyes, control, previous, lens});
}

inline Verdict Same(const Eyes& eyes, const Eyes* control = nullptr) { return JudgeSame({&eyes, control}); }

struct Rect {
    int x0, y0, x1, y1;
};

// Adds `levels` to every pixel of the rectangle.
inline void Brighten(Picture& picture, Rect rect, int levels) {
    for (int y = rect.y0; y < rect.y1; ++y) {
        for (int x = rect.x0; x < rect.x1; ++x) {
            for (int c = 0; c < 3; ++c) {
                std::uint8_t& value = picture.rgb[(static_cast<std::size_t>(y) * picture.width + x) * 3 + c];
                value = synthetic::Level(value + levels);
            }
        }
    }
}

// Adds `levels` inside discs of 45 px radius, 110 px apart: a field of bright blobs.
inline void BrightenBlobs(Picture& picture, int levels) {
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            const int dx = x % 110 - 55, dy = y % 110 - 55;
            if (dx * dx + dy * dy > 45 * 45) continue;
            for (int c = 0; c < 3; ++c) {
                std::uint8_t& value = picture.rgb[(static_cast<std::size_t>(y) * picture.width + x) * 3 + c];
                value = synthetic::Level(value + levels);
            }
        }
    }
}

// Everything outside the rectangles becomes the same flat grey in this picture.
inline void FlattenOutside(Picture& picture, const std::vector<Rect>& keep) {
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            bool kept = false;
            for (const Rect& rect : keep) kept = kept || (x >= rect.x0 && x < rect.x1 && y >= rect.y0 && y < rect.y1);
            if (kept) continue;
            for (int c = 0; c < 3; ++c) picture.rgb[(static_cast<std::size_t>(y) * picture.width + x) * 3 + c] = 128;
        }
    }
}

void PairTests();
void SameTests();
void SharpTests();
void TurnTests();
void CommandTests(const char* judge_exe);

}  // namespace judge::test
