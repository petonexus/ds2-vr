// With one eye drawn in turn both have a common field, wider than what the headset is shown of either (ds2/one_eye.h). Which part of each drawn
// eye a larger DLSS makes once more (ds2/one_eye_dlss.h), and from which picture that goes on.
#pragma once

#include <array>
#include <optional>
#include <utility>

#include "decima/dlss.h"
#include "render/part_move.h"

namespace ds2 {

struct TurnLarger {
    decima::dlss::MiddleSize size;
    std::array<decima::dlss::Tile, 2> parts{};  // of each eye, left first, from the corner of its own tile
    std::array<std::optional<render::PartMove>, 2> moves{};  // where DLSS made another part of that eye in its last picture
    bool all = false;  // the parts are the whole of each eye that was drawn: the eyes themselves can come out of it
};
// `whole` and `own` are spans of tangents: left, right, bottom, top. The part ends at the pixels nearest to the eye's own field, so that what DLSS
// makes of it goes on the headset's image pixel by pixel (render::Aligned). Never less than half of what DLSS makes of it, which is the most
// that DLSS enlarges: such a part holds more than the eye's own. Nothing where the eye itself has less than that.
std::optional<decima::dlss::Tile> OwnPart(decima::dlss::Size eye, const std::array<float, 4>& whole, const std::array<float, 4>& own, decima::dlss::Size made);
// The part as shares of its eye: left, top, width, height.
std::array<float, 4> ShareOf(const decima::dlss::Tile& part, decima::dlss::Size eye);

// How the motion of a part of an eye leads to where its pixels were in another part, both as shares. `part`: its size in pixels. `unit`: what a pixel's way
// is multiplied by in the game's vectors.
render::PartMove MoveOf(const std::array<float, 4>& now, const std::array<float, 4>& before, decima::dlss::Size part, const std::array<float, 2>& unit);

// Each eye goes on from its own last larger picture, and those of the other one between them do not count. As MiddleHistory (ds2/dlss_frames.h),
// but another part of the eye is another picture: DLSS goes on from that only with MoveOf.
class TurnHistory {
public:
    using Part = std::pair<decima::dlss::MiddleSize, std::array<float, 4>>;
    void Next(std::size_t side) { eyes_[side].before = std::exchange(eyes_[side].told, std::nullopt); }  // with the constants of that eye
    bool Follows(std::size_t side, const Part& part);
    // The part that the last picture shows, if DLSS made it at the size of this one: whether it is the same or another.
    std::optional<std::array<float, 4>> Before(std::size_t side, const Part& part) const;
    void Miss(std::size_t side) { eyes_[side].made.reset(); }  // with every picture of that eye that goes through DLSS, until Made is called
    void Made(std::size_t side, const Part& part) { eyes_[side].made = part; }

private:
    static bool Same(const std::optional<Part>& a, const Part& b);
    struct One {
        std::optional<Part> before, told, made;
    };
    std::array<One, 2> eyes_;
};

}  // namespace ds2
