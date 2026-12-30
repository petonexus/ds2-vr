#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "core/stereo_issue.h"
#include "loader/identify.h"
#include "previous_builds.h"

namespace player {
namespace fs = std::filesystem;

enum class Installed { Missing, Ours, Other, Previous };
struct Installation {
    Installed kind = Installed::Missing;
    std::string_view previous_build{};
};

enum class SaveData { Unavailable, Unverified, Empty, Metadata, Present, Mixed };
enum class LaunchPhase { Idle, Requested, Unavailable };

struct Last {
    int hz = 0, controllers = -1, control_inputs = -1;
    int eye_width = 0, eye_height = 0, drawn_width = 0, drawn_height = 0;
    int pico_limit = 0;
    bool recorded = false, native_input = false;
    core::StereoSession stereo;
};

struct SteamInstall {
    fs::path game;
    bool fresh = false;
};

// Only counts cross the loopback connection. A zero total marks work of unknown duration.
struct Progress {
    std::function<void(std::string_view, std::size_t, std::size_t)> send;
    void operator()(std::string_view stage, std::size_t done = 0, std::size_t total = 0) const {
        if (send) send(stage, done, total);
    }
};

struct Files {
    fs::path game, saves, home;
    std::wstring executable, proxy;
    std::string_view payload;
    std::span<const ds2vr::Build> builds;
    std::function<bool()> running;
    std::span<const ds2vr::Build> previous = kPreviousPlayers;

    std::string GameVersion() const;
    Installation State() const;
    SaveData Saves() const noexcept;
    void CheckReportFolder(const fs::path& destination) const;
    void Install(SaveData expected, const std::function<void()>& verify, const Progress& progress = {}) const;
    void Remove(std::string_view previous_build = {}) const;
    void Play(SaveData expected, const std::function<void()>& verify, const std::function<void()>& launch,
              const Progress& progress = {}) const;

private:
    void Ready() const;
};

class ActionLock {
public:
    explicit ActionLock(const fs::path& home);
    ~ActionLock();
    ActionLock(const ActionLock&) = delete;
    ActionLock& operator=(const ActionLock&) = delete;

private:
    void* file_;
};

std::string Read(const fs::path& path, std::uintmax_t limit = 1024 * 1024);
void Save(const fs::path& path, std::string_view text, bool replace = true);
bool Regular(const fs::path& path);
bool Directory(const fs::path& path);
void RequireLocal(const fs::path& directory);
std::string Revision(const fs::path& path);
fs::path Documents();
void Create(const fs::path& path);
bool SameFolder(const fs::path& first, const fs::path& second) noexcept;
fs::path DecodePath(std::string_view text);
SteamInstall FindSteamInstall(const fs::path& root, std::string_view app, std::wstring_view executable) noexcept;
Last LastSession(const fs::path& home, std::string_view started = {});
LaunchPhase LaunchState(const fs::path& home, std::uint64_t now) noexcept;
void MarkLaunch(const fs::path& home, std::uint64_t now);
void ForgetLaunch(const fs::path& home) noexcept;

}  // namespace player
