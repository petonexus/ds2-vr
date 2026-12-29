// Development only: the mod as a DLL that is built again and again while the game runs.
#pragma once

#include <filesystem>
#include <mutex>
#include <string>

#include "loader/host.h"
#include "loader/live/viewpoint.h"

namespace ds2vr {

class Reloader {
public:
    Reloader(Host& host, std::filesystem::path dll, Viewpoint::Camera camera = {});

    // Loads the DLL when it is not the one that was tried last. A file the linker still holds waits for the next call.
    void Poll();
    // Loads this DLL now, also when nothing in it changed, and watches it from here on.
    bool Load(const std::filesystem::path& dll, std::string& why, bool job = false);

    std::filesystem::path dll();
    Viewpoint& viewpoint() { return viewpoint_; }

private:
    struct Stamp {
        std::uint64_t written = 0, size = 0;
        bool operator==(const Stamp&) const = default;
    };
    bool Take(std::string& why);

    Host& host_;
    Viewpoint viewpoint_;
    std::mutex loading_;  // serializes changes to the active build, stamp and queue mode
    std::mutex lock_;  // the published DLL path
    std::filesystem::path dll_;
    bool job_ = false;
    Stamp tried_;
    int number_ = 0;
};

}  // namespace ds2vr
