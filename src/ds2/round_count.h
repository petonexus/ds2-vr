// Which of the game's calls for the line of a bullet are shots. With most guns each call is one. In the scope of a sniper rifle
// the game also asks for each picture where a bullet would go.
#pragma once

#include <cstdint>
#include <optional>

namespace ds2 {

class RoundCount {
public:
    static constexpr std::uint64_t kSameRoundMs = 40;  // no gun with a scope fires a second one that soon

    // `asks`: a gun with a scope. `due`: the game has a round to fire. A question in the frame of the shot finds the same one due.
    bool Fired(bool asks, bool due, std::uint64_t now) {
        if (!asks) return true;
        if (!due || (at_ && now >= at_ && now - at_ < kSameRoundMs)) return false;
        at_ = now;
        return true;
    }

private:
    std::uint64_t at_ = 0;
};

// Whether the magazine is empty, also in a frame in which it cannot be read: then it is the last count less the shots since.
class RoundsLeft {
public:
    bool Empty(std::uintptr_t gun, std::optional<std::uint32_t> loaded, std::uint64_t shots) {
        if (loaded) gun_ = gun, loaded_ = *loaded, shots_ = shots;
        return gun && gun_ == gun && shots - shots_ >= loaded_;
    }

private:
    std::uintptr_t gun_ = 0;
    std::uint64_t shots_ = 0, loaded_ = 0;
};

}  // namespace ds2
