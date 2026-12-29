#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/checklist.h"

namespace ds2 {

struct RehearsalPlan {
    std::string id;
    unsigned revision;
    std::filesystem::path path;
    core::Checklist list;
};

struct RehearsalCatalog {
    std::vector<RehearsalPlan> plans;
    std::optional<std::size_t> selected;
};

std::optional<RehearsalCatalog> ReadRehearsalCatalog(const std::filesystem::path& path, std::string& why);
std::optional<RehearsalCatalog> StartingRehearsals(std::string& why);

}  // namespace ds2
