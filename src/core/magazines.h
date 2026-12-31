// Visual cues for a hip reload. The eyes, the hands and the resulting magazines share a tracking space.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

struct Magazines {
    std::uint64_t pickup = 0;
    bool long_gun = false;
    std::optional<Pose> fresh, empty;
};

// As they were `part` of the way from one pair of pictures to the next, for a picture made between them. What only the newest has stays as it is.
Magazines Between(const Magazines& before, const Magazines& newest, float part);

// The rear well sits 24 cm back along the barrel from the ordinary rifle guide. Move the guide alone.
inline Pose MagazineGuide(Pose grip, bool rear) {
    if (rear) grip.position = grip.position + Rotate(grip.orientation, {0, .24f, 0});
    return grip;
}

struct MagazineMotion {
    std::uint64_t pickup = 0, drop = 0, seat = 0;
    bool ready = false;
    std::optional<Pose> origin, last;

    // Keep the spare in the moving well's axes. A physical reload also uses this stop to validate release.
    struct Contact {
        Pose local;
        bool flush;
        bool entered = false;  // crossed the mouth from below on this insertion
        Pose DrawGrip(bool long_gun, const Pose& right) const;
    };
    std::optional<Contact> contact;
    std::optional<Vec3> approach;  // last tracked centre below the mouth, in the gun's moving axes
    static constexpr float Depth(bool long_gun) { return long_gun ? .086f : .061f; }
    void Guide(bool long_gun, const Pose& left, const Pose& right, bool physical = false);
    Magazines Sample(std::uint64_t now, bool long_gun, const Pose& left, const Pose& right);
};

}  // namespace core
