// What the judge answers: one of three outcomes, the reason in words and the numbers behind it.
#pragma once

#include <string>

#include "json.h"

namespace judge {

// Unknown is not a pass: whatever could not be measured ends here.
enum class Outcome { Passed, Failed, Unknown };

struct Verdict {
    Outcome outcome = Outcome::Unknown;
    std::string why;
    Json metrics;

    int ExitCode() const { return outcome == Outcome::Passed ? 0 : outcome == Outcome::Failed ? 1 : 2; }
    std::string Line() const;
};

inline Verdict Passed(std::string why, Json metrics) { return {Outcome::Passed, std::move(why), std::move(metrics)}; }
inline Verdict Failed(std::string why, Json metrics) { return {Outcome::Failed, std::move(why), std::move(metrics)}; }
inline Verdict Unknown(std::string why, Json metrics = {}) { return {Outcome::Unknown, std::move(why), std::move(metrics)}; }

}  // namespace judge
