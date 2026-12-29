#include "loader/identify.h"

#include <algorithm>
#include <cctype>

namespace ds2vr {
namespace {

bool SameHex(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

std::string Describe(const Build& build) {
    return std::string(build.version) + " (" + std::to_string(build.size) + " bytes, SHA-256 " +
           std::string(build.sha256) + ")";
}

}  // namespace

bool SizeIsKnown(std::span<const Build> builds, std::uint64_t size) {
    return std::ranges::any_of(builds, [size](const Build& build) { return build.size == size; });
}

const Build* Identify(std::span<const Build> builds, std::uint64_t size, std::string_view sha256) {
    for (const Build& build : builds) {
        if (build.size == size && SameHex(build.sha256, sha256)) return &build;
    }
    return nullptr;
}

std::string ReadyLine(std::string_view exe, const Build& build) {
    return "ready: " + std::string(exe) + " is build " + Describe(build) + ". Starting the mod.";
}

std::string UnknownLine(std::string_view exe, std::span<const Build> builds, std::uint64_t size,
                        std::string_view sha256) {
    std::string wanted;
    for (const Build& build : builds) wanted += (wanted.empty() ? "" : "; ") + Describe(build);
    std::string found = std::string(exe) + " with " + std::to_string(size) + " bytes";
    if (!sha256.empty()) found += ", SHA-256 " + std::string(sha256);
    return "unknown build: wanted " + wanted + "; found " + found + ". Changing nothing; the game runs as it is.";
}

std::string UnreadableLine(std::string_view exe, unsigned long windows_error) {
    return "cannot read " + std::string(exe) + " (Windows error " + std::to_string(windows_error) +
           "). Changing nothing; the game runs as it is.";
}

}  // namespace ds2vr
