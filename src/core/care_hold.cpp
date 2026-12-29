#include "core/care_hold.h"

#include <charconv>

namespace core {

static float Number(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (at == reply.npos) return 0;
    float value = 0;
    const auto rest = reply.substr(at + key.size());
    const auto read = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    return read.ec == std::errc{} && std::isfinite(value) ? value : 0;
}

CareWord ReadCareWord(std::string_view reply) {
    if (!reply.starts_with("{\"ok\": true")) return {};
    const auto says = [&](std::string_view key) { return reply.find(key) != reply.npos; };
    return {says("\"offered\": true"), says("\"active\": true"), Number(reply, "\"least\": "), Number(reply, "\"most\": ")};
}

}  // namespace core
