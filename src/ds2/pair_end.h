// What ended the last pair. The lease and the pair each move on at once, to "armed" or "waiting for renderer", and the session
// kept only the words of the refusal to start again, so a flat screen said "waiting for matching native single views" and
// nothing of what had taken the eyes away.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "core/json.h"

namespace ds2 {

// The reason that ended a lease or a pair, and how many have ended.
struct CancelNote {
    std::uint64_t count = 0;
    std::string_view why;  // a literal, as every reason given to Cancel is
    void Set(std::string_view reason) {
        ++count;
        why = reason;
    }
};

// One line for `view pair`: what ended the lease, what ended the pair and what the lens check saw of the lease that it ended.
// Empty before any ended.
inline std::string DescribeEnd(const CancelNote& head, const CancelNote& pair, std::string_view lens) {
    if (!head.count && !pair.count) return {};
    std::string text;
    if (head.count) text = "lease #" + std::to_string(head.count) + " " + std::string(head.why);
    if (pair.count) text += (text.empty() ? "" : "; ") + ("pair #" + std::to_string(pair.count) + " " + std::string(pair.why));
    if (!lens.empty()) text += "; lens " + std::string(lens);
    return text;
}

// The session's side: the line of the last `view pair` that brought a new one, for the log and for `vr status`.
class PairEnd {
public:
    // The line when it differs from the last, else empty.
    std::string Observe(std::string_view answer) {
        auto line = core::JsonString(answer, "ended");
        if (line.empty() || line == last_) return {};
        return last_ = std::move(line);
    }
    const std::string& last() const { return last_; }

private:
    std::string last_;
};

}  // namespace ds2
