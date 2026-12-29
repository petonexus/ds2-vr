#pragma once

#include <filesystem>
#include <string>

namespace ds2vr {

enum class FaultMode { Minidump, Control };
void SaveFaults(const std::filesystem::path& folder, FaultMode mode = FaultMode::Minidump);
std::string RecentFaults();

}  // namespace ds2vr
