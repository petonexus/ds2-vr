// Per-session history. Parts end on complete JSON lines and remain on the player's PC.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ds2vr {

// 0 is off, 1 is one session, 2 persists. Only the game consumes a one-session request.
unsigned RecordMode(const std::filesystem::path& home, bool consume, bool* failed = nullptr);
bool SetRecordMode(const std::filesystem::path& home, unsigned mode);
std::filesystem::path LastRecording(const std::filesystem::path& home, std::wstring_view session = {});
// A generated part has a session prefix. Other names, including the legacy file, do not.
std::wstring_view RecordingSession(std::wstring_view part);

// Null if verification failed, empty for older profiles without a receipt.
std::optional<std::wstring> ReportSession(const std::filesystem::path& home);

struct RecordingLine {
    std::uint64_t offset = 0, file_index = 0;
    std::uint32_t volume = 0;
};

class PlayerHistory {
public:
    static constexpr std::uint64_t limit = 200'000'000;
    explicit PlayerHistory(const std::filesystem::path& home, std::uint64_t maximum = limit);
    bool BeginSession() const noexcept;
    bool Append(std::string_view line, RecordingLine* written = nullptr);
    const std::filesystem::path& Current() const { return file_; }
    const std::wstring& Session() const { return prefix_; }

private:
    std::filesystem::path home_, file_;
    std::wstring prefix_;
    std::uint64_t maximum_, bytes_ = 0, index_ = 0;
    unsigned volume_ = 0, part_ = 0;
};

}  // namespace ds2vr
