#include "core/hand_magazine.h"

#include <utility>

#include "core/gun_feel.h"

namespace core {
namespace {

constexpr std::uint8_t kNone = 0, kDrawing = 1, kReloading = 8, kPutAway = 9;
// The game itself waits one update between the piece that takes the place of the magazine and its fall.
constexpr unsigned kLoose = 2, kLooseAtMost = 20, kTries = 3;
// Loose magazines that nobody here asked for, from a mod that stopped in the middle, go back after this many updates.
constexpr unsigned kStray = 30;

}  // namespace

void HandMagazine::Home() {
    place_ = MagazinePlace::In;
    updates_ = strays_ = 0;
    drop_ = hand_ = seat_ = click_ = pull_ = rack_ = slid_ = seated_ = false;
}

MagazineStep HandMagazine::Restore() {
    Home();
    return MagazineStep::Restore;
}

void HandMagazine::Ask(MagazineWish wish) {
    switch (wish) {
        case MagazineWish::Drop: drop_ |= place_ == MagazinePlace::In; return;
        case MagazineWish::Take:
            if (place_ != MagazinePlace::Bolt) hand_ = true;
            return;
        case MagazineWish::Back:
            if (!seat_) hand_ = false;
            return;
        case MagazineWish::Seat: seat_ |= hand_; return;
        case MagazineWish::Click: click_ |= place_ == MagazinePlace::Bolt; return;
        case MagazineWish::Pull: pull_ |= place_ == MagazinePlace::Bolt; return;
        case MagazineWish::Bolt: rack_ |= place_ == MagazinePlace::Bolt; return;
    }
}

MagazineStep HandMagazine::Step(const MagazineView& view) {
    if (view.gun != gun_) {
        *this = {};
        gun_ = view.gun;
        loaded_ = view.loaded;
    }
    const auto before = std::exchange(loaded_, view.loaded);
    const bool ready = GunCanShoot(view.state);
    const bool loose = place_ == MagazinePlace::Loosening || place_ == MagazinePlace::Out || place_ == MagazinePlace::Hand;
    if (loose && !view.parts && !view.drum) Home();  // the game took both away, and shows the gun whole again
    else if (view.state == kReloading) Home();  // its own reload made two of its own, and lets go of ours by itself
    else if (view.state == kNone || view.state == kDrawing || view.state == kPutAway || !view.by_hand) {
        if (loose) return Restore();
        Home();
    } else if (loose && view.loaded > before) return Restore();  // loaded by something else than this hand

    // An empty gun may still be ready while the game owns its reload. Stop after any cleanup above.
    if (!view.by_hand || failed_) return MagazineStep::None;
    switch (place_) {
        case MagazinePlace::In:
            seat_ = rack_ = false;
            if (std::exchange(seated_, false) && view.dry) {  // the game loaded nothing, as with a bolt below
                failed_ = true;
                return MagazineStep::None;
            }
            if (view.parts && ready) {
                if (++strays_ >= kStray) return Restore();
                return MagazineStep::None;
            }
            strays_ = 0;
            if (!ready || !view.now) return MagazineStep::None;
            if (!std::exchange(drop_, false) && (view.only_asked || !(view.dry || (hand_ && view.spare)))) return MagazineStep::None;
            if (++tries_ > kTries) {
                failed_ = true;
                return MagazineStep::None;
            }
            drop_ = false;
            updates_ = 0;
            if (view.drum) {
                tries_ = 0;
                place_ = MagazinePlace::Out;
                return MagazineStep::Drop;
            }
            place_ = MagazinePlace::Loosening;
            return MagazineStep::Loosen;
        case MagazinePlace::Loosening:
            if (++updates_ < kLoose) return MagazineStep::None;
            if (!view.at_gun) return updates_ < kLooseAtMost ? MagazineStep::None : Restore();
            tries_ = 0;
            place_ = MagazinePlace::Out;
            return MagazineStep::Drop;
        case MagazinePlace::Out:
        case MagazinePlace::Hand:
            if (!view.spare) hand_ = seat_ = false;
            if (seat_) {
                Home();
                if (view.bolt) place_ = MagazinePlace::Bolt;
                else seated_ = true;
                return MagazineStep::Seat;
            }
            if (hand_ == (place_ == MagazinePlace::Hand)) return MagazineStep::None;
            place_ = hand_ ? MagazinePlace::Hand : MagazinePlace::Out;
            return hand_ ? MagazineStep::Take : MagazineStep::Back;
        case MagazinePlace::Bolt:
            // The game loaded nothing with a magazine in the gun and rounds to give: this gun is not for these hands.
            if (view.dry) {
                Home();
                failed_ = true;
                return MagazineStep::None;
            }
            // The game's own slide goes back and home in one piece, so it starts with the pull, or with B when nobody pulled.
            if (std::exchange(pull_, false) || (rack_ && !slid_)) {
                slid_ = true;
                return MagazineStep::Slide;
            }
            if (!rack_) return std::exchange(click_, false) ? MagazineStep::Click : MagazineStep::None;
            Home();
            return MagazineStep::Rack;
    }
    return MagazineStep::None;
}

}  // namespace core
