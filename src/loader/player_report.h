#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace ds2vr {

struct ReportOptions {
    std::string description;
    bool hands = false, memory = false;
    std::wstring active_session{};  // Only the VR host supplies its own session, even when the short log is blocked.
};

// Returns the finished local ZIP. Throws on failure. No caller sends the file anywhere.
std::filesystem::path PlayerReport(const std::filesystem::path& folder, const std::filesystem::path& destination,
                                   const ReportOptions& options);
std::filesystem::path LastPlayerFault(const std::filesystem::path& folder);
std::string PrivateSample(std::string_view line, bool hands);
std::string PrivateDescription(std::string_view text, std::wstring_view username, std::wstring_view profile = {});

}  // namespace ds2vr
