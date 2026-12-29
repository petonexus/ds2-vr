// What became of every fast stroke of a closed hand near an enemy, in words for the log. The game's side writes a line for each punch
// that it was asked for (ds2/fist_blows.h). Here are the others: a fist that was no punch, and every swing with a crate.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "core/fists.h"
#include "core/pose.h"

namespace xr {

class StrikeNotes {
public:
    // One hand in one frame.
    struct Hand {
        std::optional<core::Vec3> from_eyes{};  // nothing while the player has other things to do than fight
        bool closed = false, crate = false;
        bool ready = false;                     // the game says which piece it is and would strike with it
        bool asked = false;                     // this frame asks the game for a blow of this hand
        bool begun = false;                     // and the game is in one with its crate
        const char* hindered = nullptr;         // why the mod looks for no blow of this hand now
    };
    using Enemies = std::function<core::FistReport()>;

    // `enemies` is asked only when a stroke has ended.
    std::optional<std::string> Track(std::size_t side, std::uint64_t now, const Hand& hand, const Enemies& enemies);

private:
    struct Stroke {
        core::Vec3 start{};
        float way = 0, fastest = 0, out = 0;
        bool crate = false, asked = false, begun = false, opened = false, soon = false;
        const char* hindered = nullptr;
        std::uint64_t ended = 0;
    };
    struct Side {
        std::optional<core::Vec3> last;
        std::uint64_t time = 0, asked_at = 0, ready_at = 0;
        std::optional<Stroke> goes, over;  // the one under way, and the one whose line is due
    };
    std::optional<std::string> Say(std::size_t side, const Stroke& stroke, const core::FistReport& enemies);
    std::array<Side, 2> sides_{};
    unsigned said_ = 0;
};

}  // namespace xr
