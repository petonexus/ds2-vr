// Whether this process may use the simulator: only the verified package and the attended directory the runner assigned.
#pragma once

#include <windows.h>

#include <filesystem>
#include <memory>
#include <string>

namespace ds2vr {

class SimulatorPermit {
public:
    static std::unique_ptr<SimulatorPermit> Verify(std::string& error);
    ~SimulatorPermit();
    SimulatorPermit(const SimulatorPermit&) = delete;
    SimulatorPermit& operator=(const SimulatorPermit&) = delete;

    bool Staged() const;
    const std::filesystem::path& manifest() const { return manifest_; }

private:
    SimulatorPermit() = default;

    std::filesystem::path manifest_, active_, close_;
    HANDLE manifest_read_ = INVALID_HANDLE_VALUE;
    HANDLE runtime_read_ = INVALID_HANDLE_VALUE;
};

}  // namespace ds2vr
