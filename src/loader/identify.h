#pragma once
// Which build of the game is this? Plain functions with no Windows in them, so tests can reach every branch.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ds2vr {

// One executable the mod knows, as game.toml records it. The hash is 64 hexadecimal digits.
struct Build {
    std::string_view version;
    std::uint64_t size;
    std::string_view sha256;
};

// True when some build has this size. Only then is the executable worth hashing: it has 118 MB.
bool SizeIsKnown(std::span<const Build> builds, std::uint64_t size);

// The build whose size and hash both match (hash in any letter case), or nullptr.
const Build* Identify(std::span<const Build> builds, std::uint64_t size, std::string_view sha256);

// The log lines for each way the check can end. `exe` is the file name, in UTF-8.
std::string ReadyLine(std::string_view exe, const Build& build);
// `sha256` is empty when the size alone ruled the executable out.
std::string UnknownLine(std::string_view exe, std::span<const Build> builds, std::uint64_t size,
                        std::string_view sha256);
std::string UnreadableLine(std::string_view exe, unsigned long windows_error);

}  // namespace ds2vr
