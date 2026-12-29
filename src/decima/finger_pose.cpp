#include "decima/finger_pose.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace decima {
namespace {

// Two ends of one finger. Its first joint leaves the hand at an angle of its own. The next two are hinges about their
// own X, and their bends are in degrees.
struct Reach {
    core::Quat open, closed;
    std::array<float, 2> open_bends, closed_bends;
};

// Open: the game's hand at rest on foot (run S034, both hands), a few degrees straighter. Closed: a fist made
// with the measured bones, the fingers side by side, their tips on the palm and the thumb across the first two.
constexpr std::array<Reach, kFingers> kReach{{
    {{-0.2927f, 0.9302f, 0.2005f, -0.0945f}, {-0.4013f, 0.8898f, 0.1819f, 0.1184f}, {18, 20}, {39, 39}},
    {{0.0100f, -0.7728f, 0.1002f, 0.6267f}, {0.3653f, -0.5426f, 0.4642f, 0.5972f}, {16, 10}, {95, 55}},
    {{0.0144f, -0.7416f, 0.1823f, 0.6455f}, {0.3726f, -0.5069f, 0.4930f, 0.6010f}, {24, 11}, {98, 58}},
    {{0.1016f, 0.0510f, 0.0096f, 0.9935f}, {0.6151f, 0.0179f, -0.0205f, 0.7880f}, {28, 12}, {98, 58}},
    {{0.0152f, 0.1075f, -0.0529f, 0.9927f}, {0.5611f, 0.0071f, -0.0608f, 0.8255f}, {26, 14}, {95, 55}},
}};

// The thumb held up over that fist. By the numbers above the open one points between the fingers' way and the thumb's side of the hand.
// This one is 26 degrees farther to that side, in the plane of the palm, and its tip leans back by 12. Seen in the
// game on 26 December. The ring on the right thumb stands off the glove in it, and no less with this second joint at 14: the cause is open.
constexpr core::Quat kThumbUp{-0.2659f, 0.8607f, 0.4045f, -0.1574f};
constexpr std::array<float, 2> kThumbUpBends{0, -12};

}  // namespace

int FingerRole(std::string_view part) noexcept {
    constexpr std::array<std::string_view, kFingers> names{"thumb", "index", "middle", "ring", "pinky"};
    constexpr std::string_view tens = "54321";  // in the order of the names
    if (part.size() < 4 || part[0] != '0' || part[2] < '0' || part[2] > '2') return -1;
    for (std::size_t finger = 0; finger < kFingers; ++finger) {
        if (part[1] == tens[finger] && part.substr(3) == names[finger]) return static_cast<int>(finger * 3) + (part[2] - '0');
    }
    return -1;
}

PerFingerJoint<core::Quat> FingersAt(const core::HandCurl& curl) noexcept {
    PerFingerJoint<core::Quat> turns;
    for (std::size_t finger = 0; finger < kFingers; ++finger) {
        const float own = finger == kRingFinger ? curl.ring : finger == kLittleFinger ? curl.little : 0;
        const float part = finger == kThumb ? curl.thumb : finger == kIndexFinger ? curl.index : std::clamp(curl.grip + own, 0.f, 1.f);
        const auto& [open, closed, open_bends, closed_bends] = kReach[finger];
        const bool up = finger == kThumb && part < 0;
        const float way = up ? std::min(-part, 1.f) : part;
        turns[finger][0] = core::Between(open, up ? kThumbUp : closed, way);
        for (std::size_t joint = 0; joint < open_bends.size(); ++joint) {
            const float bend = open_bends[joint] + ((up ? kThumbUpBends : closed_bends)[joint] - open_bends[joint]) * way;
            const float half = bend * std::numbers::pi_v<float> / 360;
            turns[finger][joint + 1] = {std::sin(half), 0, 0, std::cos(half)};
        }
    }
    return turns;
}

}  // namespace decima
