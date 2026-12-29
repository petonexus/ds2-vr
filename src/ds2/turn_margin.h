// The field that the eyes draw: the room that a turn needs beside the headset's own, less of it while the head is calm and more of
// it in a fast turn.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "ds2/calm_margin.h"
#include "ds2/cloud_grid.h"
#include "ds2/fast_turn.h"
#include "ds2/turn_lens.h"

namespace ds2 {

class TurnMargin {
public:
    // Only with the frames of the mod's own, whose picture goes on in soft colours past its edge: the most that a fast turn opens, in
    // degrees. Below zero: no room for turns at all, to measure what it costs the game ("set own.margin"). Six instead of ten: in his
    // quick look that leaves 5% of the refreshes with a soft edge over more than 5% of the view, not 2%, but the picture keeps 61% of its
    // pixels, not 43%. In his whole session it is .3% against .2%.
    static constexpr double kOwn = 6;
    static inline const std::atomic<double>* own = nullptr;
    // `own.wide`: so much wider and higher than it would be, for a trial whose head stands still and whose picture is to be as wide as in his play.
    static inline const std::atomic<double>* wide = nullptr;
    TurnMargin& For(bool own_frames) {
        most_ = own_frames ? std::min(static_cast<float>((own ? own->load() : kOwn) * .01745329252), FastTurn::kMost) : FastTurn::kMost;
        return *this;
    }

    // `head` as it was tracked and `led` with the stick's `heading` taken in; `age` of the picture shown now; `columns` of
    // CloudColumns. With a `generator` the picture is drawn ahead of the head, which CalmMargin and FastTurn both build on.
    EyeLens Of(const EyeLens& base, core::Quat head, core::Quat led, float heading, std::int64_t time, bool on, std::int64_t age,
               bool generator, unsigned columns) {
        auto lens = turning_.FromHead(base, led, time, on, age, generator);
        if (on && columns) lens = AlignCloudGrid(base, lens, columns, head);
        else if (on && generator) lens = calm_.Of(base, lens, head, heading, time);
        lens = fast_.Open(base, lens, head, time, on && generator, most_);
        if (most_ < 0) return base;
        if (const float more = wide ? 1 + static_cast<float>(wide->load()) : 1; more > 1)
            for (auto& f : lens.fields) f.left *= more, f.right *= more, f.down *= more, f.up *= more;
        return lens;
    }

private:
    TurnLens turning_;
    CalmMargin calm_;
    FastTurn fast_;
    float most_ = FastTurn::kMost;
};

}  // namespace ds2
