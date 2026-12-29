// A scene seen through the eyes of the player's own character. The eyes stand where the character's head
// is and go along with it. The way ahead is that of the chest as a place began, and never turns by itself: where to look is his alone, as
// anywhere else in the headset. The cuts of the film mean nothing here, for the character stands where he stood. Only where the body itself
// is somewhere else from one picture to the next there is a new place, out of the dark.
//
// While the scene does not have him, hides him or films somewhere else, there are no such eyes, and SceneStand takes over.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/scene_body.h"
#include "decima/view_source.h"
#include "ds2/scene_stand.h"

namespace ds2 {

class SceneEyes {
public:
    static constexpr double kOver = .08, kBefore = .10;  // metres from the head's joint up and ahead to between the eyes
    static constexpr double kJump = .6;                  // from picture to picture: no head moves like that
    static constexpr double kComes = 25, kGoes = 40;     // metres from the film's camera, within which it films him
    static constexpr std::uint64_t kSureMs = 500;        // before the eyes are his in the middle of a shot
    static constexpr std::uint64_t kAlongMs = 50, kUpMs = 200;  // the steps of a walk are not followed up and down

    // Once per picture, with the film's own camera. Nothing when the scene is not to be seen through him.
    std::optional<SceneStand::Seen> Follow(const decima::ViewFrustum& camera, const std::optional<decima::SceneBody>& body, bool cut, std::uint64_t now);
    void Reset() { *this = {}; }

private:
    std::optional<decima::ViewFrustum> at_;
    std::array<double, 3> last_{};  // where the eyes were read in the picture before
    std::optional<std::uint64_t> since_;  // it could be his eyes
    std::uint64_t stood_ = 0, seen_ = 0;
};

// Where the eyes of that body are, with the way of the chest.
decima::ViewFrustum EyesOfBody(const decima::SceneBody::Trunk& trunk, const decima::ViewFrustum& camera);

}  // namespace ds2
