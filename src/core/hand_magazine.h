// Where the magazine of a long gun is while the player reloads by hand, and what the game has to do about it next. The gun's own
// two loose magazines, the empty one and the fresh one, exist only between the drop and the seat. Pure: the engine calls that a
// step stands for are in decima/gun_magazine.h.
#pragma once

#include <cstdint>

namespace core {

enum class MagazinePlace : std::uint8_t {
    In,         // in the gun, and the bolt is closed
    Loosening,  // the empty one is on its way out: the gun still looks whole
    Out,        // the empty one has fallen and the fresh one is nowhere to be seen
    Hand,       // the fresh one is in the left hand
    Bolt,       // the fresh one is seated, and the bolt still has to be pulled
};
enum class MagazineWish : std::uint8_t { Drop, Take, Back, Seat, Click, Pull, Bolt };  // the bolt goes back, and home
enum class MagazineStep : std::uint8_t { None, Loosen, Drop, Take, Back, Seat, Click, Slide, Rack, Restore };

// One update of the player's gun, as the game has it.
struct MagazineView {
    std::uintptr_t gun = 0;
    std::uint8_t state = 0;     // of the attack plugin
    std::uint32_t loaded = 0;
    bool dry = false;           // nothing loaded, in a gun that uses up its rounds
    bool spare = false;         // the game has rounds left for this gun, loaded or in reserve
    bool parts = false;         // both loose magazines exist and belong to this gun
    bool at_gun = false;        // the empty one is where the gun is
    bool by_hand = false;       // the player reloads by hand, with tracked hands not long ago
    bool now = false;           // and with tracked hands in this very moment
    bool bolt = true;           // a seated magazine leaves the bolt to pull. A pistol is ready at once.
    bool only_asked = false;    // the player's choice: a magazine leaves the gun on B alone
    bool drum = false;          // a revolver: nothing of the game's comes loose, and only the seat asks something of it
};

class HandMagazine {
public:
    // Once in each update of the gun. The caller does the step before the next update.
    MagazineStep Step(const MagazineView& view);
    void Ask(MagazineWish wish);
    MagazinePlace place() const { return place_; }
    std::uintptr_t gun() const { return gun_; }
    // This gun did not do what was asked of it, so it keeps the game's own reload until another gun comes.
    bool failed() const { return failed_; }

private:
    MagazineStep Restore();
    void Home();

    std::uintptr_t gun_ = 0;
    MagazinePlace place_ = MagazinePlace::In;
    std::uint32_t loaded_ = 0;
    unsigned updates_ = 0, strays_ = 0, tries_ = 0;  // tries: empties asked for in a row that never came loose
    bool drop_ = false, hand_ = false, seat_ = false, click_ = false, pull_ = false, rack_ = false, slid_ = false, failed_ = false;
    bool seated_ = false;  // one has just gone into a gun without a bolt to pull
};

}  // namespace core
