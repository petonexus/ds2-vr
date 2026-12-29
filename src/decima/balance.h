// The player's balance: how far the cargo pulls the player to one side, and the straps that bring it back. Read only, but for the moment of a punch.
#pragma once

#include <optional>

namespace decima {

struct BalanceState {
    bool active = false;  // the lean runs only while this is set
    // From -1 to 1. Positive is a load that pulls to the player's right, and asks for the left strap: the sums of the load
    // (0x10B8240) count what hangs on the right as positive. Read in the file, not seen running.
    float lean = 0;
    float raw = 0;   // the lean before it is held to -1..1
    float push = 0;  // what a strap pushes against the lean: set before the lean's update, which takes it and clears it
    float gain = 0;  // 1 until both straps are held, then lower: it scales how much the load moves the lean
    bool unstable = false;                         // UNSTABLE_BALANCE: the lean passed 0.75, or the strain is full, or the player slips
    bool right_strap = false, left_strap = false;  // GUARD_MODE_RIGHT_ACTIVE and LEFT_ACTIVE: that trigger holds a strap
    bool right_held = false, left_held = false;    // the strap held for 0.2 s (read in the file, the sides not seen)
    bool first_person = false;                     // SUBJECT_CAMERA
    // The two other gates of the lean's update (0x10B04D0), which reset it each frame while either holds: a byte of the cargo's
    // load numbers (`BS+0xE1`), and bit 32 of the controller's lock (`C+0x7388 | C+0x7390`). False when they cannot be read.
    bool load_skips = false, locked = false;
    float intensity = 0;  // 0..1: how strongly the load, the slope and the rest push the lean
};

// Nothing unless the entity's parameters are what they should be, the lean's object is there and its numbers are finite.
std::optional<BalanceState> ReadBalance(const void* player_entity) noexcept;

// The game refuses a plain blow to a player who leans by half of the limit or more, and mostly asks for a slip in its place
// (0x1120420, the last test of the fighting plugin's try-start). This shows it a player who still stands well while it asks
// for a punch that a real fist has thrown, and gives the lean back afterwards.
class LeanAside {
public:
    static constexpr float kRefuses = .5f, kStands = .49f;
    explicit LeanAside(const void* player_entity) noexcept;  // null does nothing
    ~LeanAside();
    LeanAside(const LeanAside&) = delete;
    LeanAside& operator=(const LeanAside&) = delete;
    float was() const noexcept { return was_; }  // how far the player leans, to either side; 0 when it cannot be read

private:
    float* lean_ = nullptr;
    float was_ = 0, shown_ = 0;
};

}  // namespace decima
