#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "loader/player_history.h"

namespace ds2vr {

class Host;

// Lives on the same thread as the player's host. Only a requested ZIP gets a separate writer.
class PlayerRecord {
public:
    explicit PlayerRecord(Host& host);
    void Tend() noexcept;
    void Display(const std::string& status);
    static constexpr std::uint64_t limit = PlayerHistory::limit;

private:
    void Sample(unsigned mark, std::uint64_t mark_tick);
    Host& host_;
    std::filesystem::path folder_;
    PlayerHistory history_;
    std::uint64_t next_ = 0;
    bool persistent_ = false;
    std::string module_hash_;
    unsigned marks_ = 0, hz_ = 0;
    std::string resolution_, source_;
    int controllers_ = -1;
};

}  // namespace ds2vr
