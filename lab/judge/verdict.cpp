#include "verdict.h"

namespace judge {

std::string Verdict::Line() const {
    const char* word = outcome == Outcome::Passed ? "passed" : outcome == Outcome::Failed ? "failed" : "unknown";
    return "{\"verdict\": \"" + std::string(word) + "\", \"why\": " + Quoted(why) + ", \"metrics\": " + metrics.str() + "}";
}

}  // namespace judge
