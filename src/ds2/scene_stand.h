// Where the player stands in a scene that is seen all around them, and how the picture gets from one place to the next. The game cuts,
// turns and moves its camera as a film does. In a headset a world that turns or slides by itself makes people sick, so here it does
// neither: the player stands where the shot began, upright, and looks around by themself. Once the game's camera has gone too far from
// there the picture goes dark for a moment, and they stand where it is now. A cut comes out of the dark as well.
//
// A camera that never rests within a shot would only blink. It goes to the big screen, with its depth, up to a cut. Cuts are no such
// reason, however fast they come: a film lives by them, and he saw the world around him give way to the screen in the middle of a scene
// after four in 2 s (his test of 26 December 2026, 13:51).
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/view_source.h"

namespace ds2 {

// How a scene that the game draws as it goes is shown. The numbers are those of the setting (core::FitKey::SceneWay), which has no Flat
// since 26 December 2026: that is left for what has no depth to show, on the very place and size of the window.
enum class SceneWay : std::uint8_t { Flat, Window, Around, Eyes };

class SceneStand {
public:
    static constexpr float kFar = 1, kTurned = 35;  // metres and degrees from where they stand to where the camera is now
    // A camera that was at rest and is that far off in the next picture has cut, whatever the game says of it. One that does so again before
    // the light is back flies along, in steps that are longer than a picture.
    static constexpr float kRests = kFar / 4;
    static constexpr std::uint64_t kOutMs = 120, kInMs = 250;  // into the dark, and out of it
    // So many new places within that time are too many, without a cut. The big screen then has the scene for at least kScreenMs, up to a cut.
    static constexpr std::size_t kPlaces = 4;
    static constexpr std::uint64_t kRestlessMs = 5000, kScreenMs = 3000;

    struct Seen {
        SceneWay way = SceneWay::Around;    // never Flat
        decima::ViewFrustum view{};         // of a head that looks straight ahead: level, with the depths of the game's camera
        float light = 1;                    // from 0 to 1
        bool moved = false;                 // nothing leads here from the picture before
    };
    // Once per picture, with the game's own camera. `cut`: the game says that nothing leads to it from the last one.
    Seen Follow(const decima::ViewFrustum& camera, bool cut, std::uint64_t now);
    void Reset() { *this = {}; }

private:
    bool Restless(std::uint64_t now) const { return places_[0] && now - *places_[0] < kRestlessMs; }
    bool Jumps(const decima::ViewFrustum& camera, std::uint64_t now);
    void StandAt(const decima::ViewFrustum& camera, std::uint64_t now);
    void CountPlace(std::uint64_t now);

    std::optional<decima::ViewFrustum> at_;
    std::optional<std::array<double, 3>> last_;  // where the camera was in the picture before
    double step_ = 0;                            // and how far it had come by then
    std::array<std::optional<std::uint64_t>, kPlaces> places_{};  // when the last ones were taken without a cut, oldest first
    std::optional<std::uint64_t> leaves_, screen_;                // since when it goes dark, and since when the big screen has it
    std::optional<std::uint64_t> jumped_;                         // when it was last that far off after a rest
    std::uint64_t stood_ = 0;
};

// The camera's own place and heading, upright. One that looks straight up or down keeps `before`'s heading, or takes the way its
// picture stands.
decima::ViewFrustum Level(const decima::ViewFrustum& camera, const decima::ViewFrustum* before = nullptr);

// The distance at which the two pictures of a shot meet on the big screen. The camera's focus may travel within a shot: this follows it
// slowly, and jumps with a cut.
class SceneSubject {
public:
    float Follow(float focus, bool cut, std::uint64_t now);
    void Reset() { *this = {}; }

private:
    float at_ = 0;
    std::uint64_t last_ = 0;
};

}  // namespace ds2
