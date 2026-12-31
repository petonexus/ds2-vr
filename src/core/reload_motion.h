// Bring a magazine up from the hip, or pull back and return beside or on the fore-end of an aimed long gun.
#pragma once

#include <utility>

#include "core/grip_sample.h"
#include "core/magazines.h"
#include "core/rumble.h"

namespace core {

struct ReloadTarget {
    std::uint16_t id;
    bool long_gun;
    bool drum = false;  // a revolver: the hand shows nothing, and its fist loads the gun as it arrives there
    bool rear = false;  // the well is behind the shooting grip
    bool operator==(const ReloadTarget&) const = default;
};

// Where the left hip carries the spare, in the space of the eyes. The hips turn slowly after a level gaze and stay put
// while the player looks down for the magazine, or it would run away from the eyes that search for it.
class Hips {
public:
    Pose Magazine(const Pose& eyes, std::uint64_t now);

private:
    std::optional<float> yaw_;
    std::uint64_t last_ = 0;
};

class ReloadMotion {
public:
    // Only for a firearm in the hand, aimed or not. Both poses are in the same space, before a turn by stick.
    // A fore-end stroke needs still feet, but a magazine lift can continue when the player moves.
    bool Press(std::uint64_t located_ms, ReloadTarget target, const Pose& eyes, const GripSample& hands, bool grip_active,
               bool supporting = false, bool allow_rack = true, bool aimed = true, bool offered = true, bool physical = false);
    // Suppress an accidental trigger squeeze after ejection, on the return stroke and during the reload pulse.
    bool GuardTrigger(std::uint64_t located_ms) const {
        return located_ms < until_ || pending_ || pause_ || (carry_ && (props_.drop || (carry_->rack && carry_->rack->back)));
    }
    // The game takes the reload from the aim. Hold it from the well until the request has left.
    bool WantsAim(std::uint64_t located_ms) const {
        return pending_ || (props_.seat && located_ms < until_) || (carry_ && props_.ready);
    }
    // A magazine is in the hand, or just seated and on its way to the game. Neither depends on what the rest of the body does.
    bool Carrying(std::uint64_t located_ms) const { return (carry_ && !carry_->rack) || Seated(located_ms); }
    // The hand has opened at the gun, and the reload is due. From here only the gun matters, wherever the left hand goes.
    bool Seated(std::uint64_t located_ms) const { return props_.seat && (pending_ || located_ms < until_); }
    // The gun that a magazine is for while the game does not offer one: for a moment after a loss, or once it is seated.
    std::optional<ReloadTarget> Target(std::uint64_t located_ms) const {
        return pause_ || located_ms <= grace_ || (offered_ && Seated(located_ms)) ? std::optional(weapon_) : std::nullopt;
    }
    // For a sample in which a hand that still matters is out of sight. True while the magazine waits, in the closed hand or in
    // the gun. A longer loss, the trigger, or before the opening an opened hand or a vanished grip, drops it and says why.
    bool Wait(std::uint64_t located_ms, const GripSample& hands, bool grip_active);
    // The game calls the left hand busy for a reply as the gun rises to the aim. True while that is too short to take the
    // magazine out of the closed hand.
    bool Outlasts(std::uint64_t located_ms, bool busy);
    void Sent() { sent_ = true; }  // the game took the first sample of the press
    // A hand lost for a moment on its way to the hip keeps its open grip. Nothing already taken survives.
    void Lose() {
        if (!carry_ && !pending_ && until_ <= last_.value_or(0)) return;
        *this = {};
        refusal_ = "tracking_lost";
    }
    // Why the last pickup or seating stopped, once. Null when nothing was refused since.
    const char* TakeRefusal() { return std::exchange(refusal_, nullptr); }
    Magazines Show(const Pose& left, const Pose& right) {
        return props_.Sample(last_.value_or(0), weapon_.long_gun, left, MagazineGuide(right, weapon_.rear));
    }
    void GuideMagazine(GripSample& drawn) const {
        if (drawn.magazine && !drawn.paused && props_.contact && drawn.grips[0] && drawn.grips[1])
            drawn.grips[0] = props_.contact->DrawGrip(weapon_.long_gun, MagazineGuide(*drawn.grips[1], weapon_.rear));
    }
    bool Pumped() const { return pumped_; }
    // All pad samples of one short press carry the same deadline.
    std::uint64_t request_deadline() const { return until_; }
    const MagazineMotion& motion() const { return props_; }
    Tick TakeTick() { return std::exchange(tick_, {}); }

private:
    // Count new travel beyond jitter, even when 90 Hz samples are less than 3 mm apart.
    // One jump can contribute only one sample and rocking across the same point cannot add travel.
    struct Stroke {
        float mark = 0;
        unsigned samples = 0;
        bool Advance(float distance) {
            if (distance > mark + .003f) {
                mark = distance;
                ++samples;
            }
            return samples >= 3;
        }
    };
    struct Rack {
        Vec3 barrel;
        bool fore_end = false, supported = false;
        Stroke pull{}, returning{};
        float furthest = 0;
        bool back = false;
        std::uint64_t returned = 0;
    };
    struct Carry {
        std::uint64_t since;
        Vec3 eyes, gun, start, last;
        Stroke lift{};
        std::optional<Rack> rack{};
        std::uint64_t ready = 0;  // when the hand was last at the well
        bool told = false;        // it has left the hip, and the hand has felt it
    };
    std::optional<Carry> carry_;
    std::optional<std::uint64_t> pause_;  // since when a hand is out of sight
    std::uint64_t grace_ = 0;             // after a loss the game may take until then to offer the magazine again
    bool offered_ = true;                 // whether it has
    std::optional<std::uint64_t> busy_;   // since when the game calls the left hand busy
    bool sent_ = false;
    MagazineMotion props_;
    std::optional<std::uint64_t> last_;
    std::uint64_t until_ = 0;
    ReloadTarget weapon_{};
    Tick tick_{};
    bool open_ = false, pumped_ = false, hip_near_ = false;
    std::uint64_t reaching_ = 0;  // a grip closed on its way to the hip still takes the magazine until then
    std::uint64_t pending_ = 0;   // seated, waiting this long at most for the game's aim
    std::optional<std::uint64_t> aimed_since_;
    const char* refusal_ = nullptr;
};

}  // namespace core
