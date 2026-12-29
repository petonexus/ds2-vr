// Local evidence for a fresh-game visit in an isolated simulator profile.
#pragma once

#include <cstdint>
#include <filesystem>

#include "core/json_read.h"

namespace ds2vr {

class Host;
class Viewpoint;

class PlayerWalk {
public:
    explicit PlayerWalk(const std::filesystem::path& home);
    void Observe(Host& host, Viewpoint& camera) noexcept;

private:
    bool Body(Host& host, double& distance);
    std::filesystem::path target_;
    bool started_ = false, anchored_ = false;
    unsigned epoch_ = 0;
    double x_ = 0, y_ = 0, dx_ = 0, dy_ = 0;
    std::uint64_t last_ = 0;
};

}  // namespace ds2vr
