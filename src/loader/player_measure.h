#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ds2vr {

// The launcher arms the next game under its action lock, before asking Steam to open it.
bool RequestPlayerMeasure(const std::filesystem::path& home, std::uint64_t now);
// With the launcher's action lock held, only for the page which asked at issued.
bool UpdatePlayerMeasure(const std::filesystem::path& home, std::uint64_t issued, std::uint64_t now, bool cancel);
void EndQueuedPlayerMeasure(const std::filesystem::path& home, std::uint64_t issued);
void CancelPlayerMeasure(const std::filesystem::path& home) noexcept;
std::string PlayerMeasureStatus(const std::filesystem::path& home, bool running, bool opening, std::uint64_t now);

class PlayerMeasure {
public:
    explicit PlayerMeasure(std::filesystem::path home);
    ~PlayerMeasure();
    PlayerMeasure(const PlayerMeasure&) = delete;
    PlayerMeasure& operator=(const PlayerMeasure&) = delete;

    // Polls the launcher at most twice per second. Observe each time it requests a fresh VR status.
    bool Wants(std::uint64_t now) noexcept;
    void Observe(std::uint64_t now, std::string_view status, int faults, bool simulator) noexcept;

private:
    struct Settings {
        unsigned hz = 0, mode = 0, eye_height = 0, eye_width = 0, scale = 0, target = 0;
        std::string picture;
        bool one_eye = false;
        bool operator==(const Settings&) const = default;
    };
    struct Sample {
        Settings setting;
        std::uint64_t frame_tick = 0, unique = 0, matched = 0, other = 0;
        unsigned effective = 0, width = 0, height = 0;
        double rate = 0;
        std::optional<double> camera_ms, free_mb;
        bool ready = false, whole_refused = false;
    };
    struct Visit {
        unsigned width = 0, height = 0;
        std::vector<double> rates, camera_times;
        std::optional<double> free_mb;
        unsigned memory_samples = 0;
    };

    static Sample ReadSample(std::string_view status);
    bool Claim(std::uint64_t now);
    bool Publish(std::string_view phase, unsigned seconds = 0, std::string_view why = {}, std::string_view result = "null");
    void Stop(std::string_view phase, std::string_view why = {}, std::string_view result = "null");
    std::string Summarize() const;

    std::filesystem::path home_;
    void* launcher_ = nullptr;
    void* presence_ = nullptr;
    std::string ticket_;
    std::optional<Settings> settings_;
    std::array<Visit, 4> visits_;
    std::uint64_t next_ = 0, until_ = 0, warm_ = 0, began_ = 0, last_frame_ = 0, last_observed_ = 0, told_ = 0;
    std::uint64_t last_unique_ = 0, issued_ = 0, last_matched_ = 0, last_other_ = 0;
    unsigned visit_ = 0, elapsed_ = 0;
    bool tried_ = false, simulator_ = false;
};

}  // namespace ds2vr
