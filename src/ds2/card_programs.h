// Which programs have memory on the graphics card, and how much of it lies outside, in the computer's own. In his R39 test other programs
// kept the card busy after a load and 30 pairs a second became 7: whose memory had been pushed out nobody could say afterwards.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ds2 {

struct CardProgram {
    std::string name;  // of its file, without the ending
    std::uint64_t on = 0, outside = 0;  // MB
};
struct CardPrograms {
    std::vector<CardProgram> known;  // the one with the most memory first
    unsigned closed = 0;             // programs that Windows does not let this one ask about
};

// Of the card with this name. Asks Windows about each program and takes some milliseconds: for a thread that no frame waits for.
CardPrograms ReadCardPrograms(LUID card);
// "DS2 13000+600, other 900+0, 3 more 120+10 (MB on the card + outside); 40 are closed to us": the `most` largest by name, the rest as one.
std::string LineOf(const CardPrograms& programs, std::size_t most = 5);

}  // namespace ds2
