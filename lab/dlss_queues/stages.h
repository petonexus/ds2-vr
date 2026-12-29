// The questions of #134, in order, from the cheapest to the longest. Each answer is told as soon as it is there.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "bench.h"

namespace queues {

struct Wanted {
    UINT eyes = 2;             // whose DLSS goes beside the drawing
    double drawing_ms = 10;    // how long that drawing is by itself
    std::optional<UINT> units; // that much of it instead, without looking for the time
    bool beside = true;        // false: only whether it runs, whether the picture is the same, and the time alone
    UINT frames = 24, rounds = 3;
};

struct Answers {
    std::size_t colours = 0;                        // in the picture everything is held against
    Difference again, compute, beside;              // the drawing queue once more; the compute queue; the compute queue beside drawing
    double alone_direct = 0, alone_compute = 0;     // us, all the wanted eyes
    struct Beside {
        Drawing drawing;
        UINT units;
        double drawing_alone, drawing_beside;       // us
        Saved saved;                                // of the whole frame
    };
    std::vector<Beside> drawings;
    Saved split;                                    // two eyes, one on each queue, against one after the other
    double mb_before = 0, mb_used = 0, mb_released = 0, mb_again = 0;
    bool whole = false;                             // false: the time ran out first

    bool same() const { return colours > 1 && compute.pixels <= again.pixels && beside.pixels <= again.pixels; }
};

Answers Ask(Bench& bench, const Wanted& wanted, const std::function<void(const std::string&)>& say);

}  // namespace queues
