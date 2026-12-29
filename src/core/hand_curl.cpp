#include "core/hand_curl.h"

#include <algorithm>
#include <cmath>

namespace core {

float Eased(float from, float to, float passed_ms, float follow_ms) {
    return from + (to - from) * (1 - std::exp(-passed_ms / follow_ms));
}

HandCurl CurlSmoother::Step(std::uint64_t now, const HandCurl& target) {
    constexpr float kFollowMs = 45;
    const float passed = last_ ? static_cast<float>(now - std::min(now, *last_)) : INFINITY;
    for (const auto finger : {&HandCurl::index, &HandCurl::grip}) {
        curl_.*finger = Eased(curl_.*finger, std::clamp(target.*finger, 0.0f, 1.0f), passed, kFollowMs);
    }
    for (const auto finger : {&HandCurl::thumb, &HandCurl::ring, &HandCurl::little})  // the thumb goes up from the controller too
        curl_.*finger = Eased(curl_.*finger, std::clamp(target.*finger, -1.0f, 1.0f), passed, kFollowMs);
    last_ = now;
    return curl_;
}

}  // namespace core
