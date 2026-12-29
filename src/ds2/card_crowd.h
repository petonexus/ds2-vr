// Whether other programs keep the card busy in place of the game. On 25 December 2026 a load filled the card, and from then on the game drew
// 22 % of the time and other programs 67, where they need 10: 7 pairs a second instead of 30 until he closed the game, though the game never went
// over what Windows grants it. What lay outside the card was most likely the headset's own: each refresh about both eyes' pictures went over the bus and back.
#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "core/live.h"
#include "ds2/card_clock.h"

namespace ds2 {

// Once a second. In 1454 seconds of his R39 test in which all was well others drew for 24 % of the time at most, in 23 slow ones for 48 at least.
class CrowdRule {
public:
    static constexpr float kCrowded = .4f, kOver = .3f;
    static constexpr unsigned kLasts = 3, kEnds = 2;  // looks in a row
    // `others`: the part of the last second in which the card drew for them. None: not known, and nothing changes. `pairs`: the game draws some.
    bool See(std::optional<float> others, bool pairs);

private:
    bool crowded_ = false;
    unsigned in_row_ = 0;
};

// The parts of the time since the last call: all programs, the game alone, and Windows moving memory about. The others have that too.
struct CardParts {
    float all = 0, game = 0, paging = 0;
    float others() const { return all > game ? all - game : 0; }
};
class CardPartsReader {
public:
    CardPartsReader(std::array<CardWork, 3> work, std::function<double()> seconds);  // in the order of CardParts
    std::optional<CardParts> Read();

private:
    std::array<CardWork, 3> work_;
    std::function<double()> seconds_;
    std::array<std::optional<std::int64_t>, 3> had_;
    double at_ = 0;
};

// Stand-ins of a trial, for a card that must not be filled: `card.grant`, MB that count as granted in place of Windows' number, and `card.others`,
// percent that count as drawn for others. 0, as at every opening: what is so. Null when the mod goes.
void HearCard(const live::Host* host);
std::uint64_t GrantOf(std::uint64_t windows);  // MB
float OthersOf(float read);

}  // namespace ds2
