#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "core/fit.h"

namespace ds2vr::detail {

// RunMod lives for the whole game. Keep the reader here so the panel can replace fit.json on Windows.
inline core::PlayerOptions ReadPlayerOptions(const std::filesystem::path& folder) {
    if (folder.empty()) return {};
    std::ifstream file(folder / "fit.json", std::ios::binary);
    if (!file) return {};
    auto fit = core::Fit::FromJson(std::string{std::istreambuf_iterator<char>(file), {}}).value_or(core::Fit{});
    return fit.Player();
}

}  // namespace ds2vr::detail
