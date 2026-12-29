// Whether the player's head is down in the room, as in a crouch. The height is the head's in the neutral frame of the
// session: metres, up is positive, and 0 is where the first pose was. The head goes down below -0.25 m and comes up again
// above -0.15 m, so one that wavers about a single line does not flicker. The player's fit may set how deep the first line is;
// the second is always 10 cm above it.
#pragma once

#include <optional>

namespace core {

class HeadDown {
public:
    static constexpr float kDown = -0.25f, kUp = -0.15f, kBand = 0.1f;  // metres: the standard line, its rise, and how far apart

    // How far below where it began the head goes to be down, in metres. A head that is down stays so until it is above the
    // line that this puts `kBand` over it.
    void SetDepth(float metres) {
        down_at_ = -metres;
        up_at_ = -metres + kBand;
    }

    void Reset() { down_ = false; }

    // Once per frame. A head that is not tracked has no height, and leaves things as they were.
    bool Follow(std::optional<float> height) {
        if (!height) return down_;
        if (!down_ && *height < down_at_) down_ = true;
        else if (down_ && *height > up_at_) down_ = false;
        return down_;
    }

private:
    bool down_ = false;
    float down_at_ = kDown, up_at_ = kUp;
};

}  // namespace core
