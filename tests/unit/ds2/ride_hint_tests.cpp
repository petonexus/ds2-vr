#include "ds2/ride_hint.h"

#include "core/hand_reach.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "ride hint: %s\n", what);
    std::exit(1);
}

void VehicleBesideHim() {
    const int player = 0, other = 0;
    ds2::ApartHint hint;
    std::optional<decima::TakeApart> game = decima::TakeApart{true, .5f};
    int looks = 0;
    const auto read = [&](const void*) { ++looks; return game; };
    Check(hint.Follow(&player, 1000, read)->allowed, "the vehicle may come apart");
    hint.Follow(&player, 1011, read);
    Check(looks == 1, "it looks 25 times a second, not with every picture");
    game.reset();
    Check(hint.Follow(&player, 1050, read) && hint.Follow(&player, 1190, read), "a look that misses ends no hold");
    Check(!hint.Follow(&player, 1250, read), "a vehicle that is not there any more does");
    game = decima::TakeApart{false, 0};
    Check(!hint.Follow(&player, 1300, read)->allowed && !hint.Follow(nullptr, 1311, read), "nothing is offered away from the world");
    game.reset();
    Check(!hint.Follow(&other, 1322, read), "and one player's offer is not another's");
}

void ZiplinePressBelongsToOneDestination() {
    ds2::ZiplineHint hint;
    const int player = 0, other = 1;
    decima::ZiplineChoice choice{true, 2, 2, true, true, true, true, 2, 41};
    int looks = 0;
    const auto read = [&](const void*) { ++looks; return std::optional(choice); };
    Check(hint.Follow(&player, 100, true, read) && hint.Follow(&player, 140, true, read),
          "A or B held on arrival leaves the destination visible");
    Check(hint.Follow(&player, 150, false, read) && !hint.Follow(&player, 160, true, read) && looks == 2,
          "a fresh press dismisses the card even between native samples");
    choice.selected = 1;
    Check(!hint.Follow(&player, 180, true, read), "moving the same destination in the list keeps it dismissed");
    choice.target_id = 42;
    const auto next = hint.Follow(&player, 220, true, read);
    Check(next && next->target_id == 42, "holding the press through a change cannot dismiss the next destination");
    choice.target_id = 41;
    Check(hint.Follow(&player, 260, false, read) && !hint.Follow(&player, 270, true, read),
          "returning to the first destination offers it again");
    choice.gate = false;
    Check(!hint.Follow(&player, 300, true, read), "the native gate hides the dismissed choice");
    choice.gate = true;
    Check(hint.Follow(&player, 340, true, read) && hint.Follow(&player, 350, false, read),
          "a reopened gate cannot inherit the press");
    Check(hint.Follow(&other, 360, true, read) && hint.Follow(&other, 370, false, read),
          "a new player gets a fresh choice");
    Check(!hint.Follow(nullptr, 380, false, read) && hint.Follow(&other, 390, true, read),
          "a menu or lost controller cannot dismiss the card on return");
}

// The truck of his headset session: the game had its prompt ready, and the mod drew its own X over it.
void GamePromptComesFirst() {
    using enum decima::RideAction;
    constexpr auto kWait = ds2::RideHint::kNativeFirstMs;
    for (const std::uint64_t step : {8, 11, 14, 33}) {  // 120, 90, 72 and 30 pictures a second
        const int player = 0;
        const auto read = [](const void*) { return decima::RideOffer{Truck, 7, 42}; };
        const auto drawn = [&](auto& hint, std::uint64_t from, std::uint64_t until, bool native, bool coming) {
            std::uint64_t first = 0;
            for (auto now = from; now < until; now += step)
                if (hint.Follow(&player, now, native, read, false, coming) == Truck && !first) first = now;
            return first;
        };
        ds2::RideHint hint;
        Check(!drawn(hint, 1000, 1400, false, true), "the mod's X waits while the game has a prompt to show");
        Check(!drawn(hint, 1400, 3000, true, true), "and never comes with the game's one in view");
        Check(!drawn(hint, 3000, 3000 + kWait - 2 * step, false, true), "nor for the moment in which that one changes");

        ds2::RideHint none;
        const auto alone = drawn(none, 1000, 1400, false, false);
        Check(alone && alone <= 1000 + 40 + 2 * step, "the X is there at once where the game has none");

        ds2::RideHint late;
        const auto shown = drawn(late, 1000, 3000, false, true);
        Check(shown >= 1000 + kWait && shown <= 1000 + kWait + 40 + 3 * step, "a prompt that never comes into view leaves him the X");
        Check(late.Follow(nullptr, 3001, false, read, false, true) == None && !drawn(late, 3010, 3010 + kWait / 2, false, true),
              "after a menu the game's one has its turn again");
    }
}

// A look at a standing offer misses now and then (one in thirteen beside a truck, run S097). Whenever that is, and
// however fast the pictures come, the hand that closes then uses the truck all the same.
void AMissedLookLosesNoClosing() {
    using enum decima::RideAction;
    for (const std::uint64_t step : {8, 11, 22, 33}) for (const int misses : {1, 2}) {
        if (step == 33 && misses == 2) continue;  // at 30 pictures a second a look takes 66 ms, and only one miss is outlasted
        int lost = 0, closings = 0;
        for (std::uint64_t closes = 1500; closes < 1500 + step; ++closes) for (int missed = 5; missed < 45; ++missed) {
            const int player = 0;
            int looks = 0;
            ds2::RideHint hint;
            core::ReachUse use;
            const core::Pose head{{}, {0, 1.6f, 0}};
            core::SignHands hands;
            for (std::size_t side = 0; side < 2; ++side) hands[side].grip = core::Pose{{}, {side ? .2f : -.2f, .9f, 0}}, hands[side].free = true;
            hands[1].grip = core::Pose{{}, {.15f, 1.3f, -.5f}};
            bool pressed = false;
            for (std::uint64_t now = 100 + closes % step; now < closes + 400; now += step) {
                hint.Follow(&player, now, false, [&](const void*) {
                    const int look = looks++;  // two misses with a good look between them are the worst case
                    return look == missed || (misses == 2 && look == missed + 2) ? decima::RideOffer{Unavailable} : decima::RideOffer{Truck, 7, 42};
                }, pressed);
                if (now >= closes) hands[1].curl.grip = 1;
                pressed = use.Follow(now, head, core::FloorAxesOf(head), hands,
                                     hint.offered() == Truck ? core::UseOffer::Tap : core::UseOffer::None, true, hint.truck_target());
                if (pressed) break;
            }
            ++closings;
            lost += !pressed;
        }
        if (lost) std::fprintf(stderr, "ride hint: %d of %d closings lost, a picture every %d ms, %d missed\n", lost, closings, static_cast<int>(step), misses);
        Check(!lost, "a closing hand uses the truck, whichever look at it was missed");
    }
}

}  // namespace

int main() {
    VehicleBesideHim();
    ZiplinePressBelongsToOneDestination();
    GamePromptComesFirst();
    AMissedLookLosesNoClosing();
    ds2::ZiplineHint line;
    int observer = 0;
    decima::ZiplineChoice choice{true, 2, 2, true, true, true, true, 2, 41};
    const auto sample = [&](const void*) { return std::optional(choice); };
    auto selected = line.Follow(&observer, 100, false, sample);
    Check(selected && selected->selected == 2, "the HUD uses the native chosen destination");
    Check(!line.Follow(&observer, 110, true, sample) && !line.Follow(&observer, 150, false, sample), "A or B dismisses only that choice");
    choice.target_id = 42;
    choice.selected = 1;
    Check(line.Follow(&observer, 200, false, sample).has_value(), "a new choice can appear");
    choice.gate = false;
    Check(!line.Follow(&observer, 250, false, sample), "the card disappears with the native gate");
    Check(!line.Follow(nullptr, 255, false, sample), "a menu or lost local view hides the card");

    using enum decima::RideAction;
    int a = 0, b = 1;
    ds2::RideHint hint;
    int calls = 0;
    decima::RideOffer offered{Truck, 1, 42};
    const auto read = [&](const void*) { ++calls; return offered; };
    Check(hint.Follow(&a, 100, false, read) == None && !hint.truck_target(), "one transient record is insufficient");
    Check(hint.Follow(&a, 105, false, read) == None && calls == 1, "headset ticks do not all read player memory");
    Check(hint.Follow(&a, 150, false, read) == Truck && calls == 2 && hint.truck_target() == 42, "same ticket and target on two observations");
    Check(hint.Follow(&a, 151, true, read) == None, "a native prompt owns its space immediately");
    Check(hint.Follow(&a, 200, false, read) == Truck, "the confirmed offer is still active");
    offered.target = 43;
    Check(hint.Follow(&a, 250, false, read) == None && !hint.truck_target(), "a different vehicle needs its own confirmation");
    ++offered.ticket;
    Check(hint.Follow(&a, 300, false, read) == None, "an offer returning to the same vehicle is still new");
    offered.action = Motorcycle;
    Check(hint.Follow(&a, 350, false, read) == None && hint.Follow(&a, 400, false, read) == Motorcycle, "bike confirmed");
    Check(hint.Follow(nullptr, 401, false, read) == None, "menu, tracking loss, X press or seat clears the prompt");
    Check(hint.Follow(&a, 402, false, read) == None && hint.Follow(&a, 452, false, read) == Motorcycle, "reacquire on foot");
    Check(hint.Follow(&b, 460, false, read) == None, "a new player cannot inherit an offer");
    Check(hint.Follow(&b, 800, false, read) == None && hint.Follow(&b, 850, false, read) == Motorcycle, "a stall breaks confirmation");
    Check(hint.Follow(&b, 700, false, read) == None, "backwards time clears");
    for (auto action : {Terminal, Construction, TerminalTap, ConstructionTap, Truck, Motorcycle, LadderTap}) {
        const bool hold = action == Terminal || action == Construction;
        offered = {action, 1, 200};
        Check(hint.Follow(&a, 1000, false, read, true) == None && hint.Follow(&a, 1050, false, read, true) == None,
              "do not invite the player to press an already held button");
        Check(hint.Follow(&a, 1100, false, read) == None && hint.Follow(&a, 1150, false, read) == action,
              "button available on a fresh ticket");
        Check(hint.Follow(&a, 1151, false, read, true) == (hold ? action : None), "a hold survives the press, a tap vanishes");
        Check(hint.Follow(&a, 1200, true, read, true) == None, "native text wins during a hold");
        Check(hint.Follow(&a, 1250, false, read, true) == (hold ? action : None), "a continuing hold needs its live ticket");
        ++offered.ticket;
        Check(hint.Follow(&a, 1300, false, read, true) == None && hint.Follow(&a, 1350, false, read, true) == None,
              "the next ticket cannot inherit a press");
    }
    for (auto state : {None, Board, Disabled, Unavailable}) {
        offered.action = state;
        Check(hint.Follow(&a, 1000, false, read) == None && hint.Follow(&a, 1050, false, read) == None,
              "no button without explicit native entry permission");
    }
    const decima::RideOffer missed{Unavailable};
    for (const auto action : {Truck, Motorcycle, Board}) {
        offered = {action, 3, 43};
        hint.Follow(&a, 1800, false, read);
        Check(hint.CutInTarget(&a, 1810, offered) == 43 && hint.CutInTarget(&a, 1810, missed) == 43,
              "the way onto each vehicle has a cut-in to leave out, also when this one look misses");
        Check(hint.CutInTarget(&a, 1810, {action, 4, 44}) == 44, "what the pad has selected now goes before the last look");
        Check(!hint.CutInTarget(&a, 1810, {}) && !hint.CutInTarget(&a, 1810, {Disabled, 3, 43}) && !hint.CutInTarget(nullptr, 1810, offered),
              "nothing on offer, a refusal or no player on foot arms nothing");
        Check(!hint.CutInTarget(&b, 1810, missed) && !hint.CutInTarget(&a, 1901, missed) && !hint.CutInTarget(&a, 1799, missed),
              "nor does another player's look or an old one");
        Check(!hint.CutInTarget(&a, 1810, {action, 0, 43}), "a candidate without a native ticket cannot arm it");
    }
    struct View { const void* player; int set; };
    ds2::ViewOnFoot<View> foot;
    Check(!foot.Before(&a, 2000), "no camera was seen yet");
    foot.Keep(&b, {&a, 177}, 1970);
    const auto* seen = foot.Before(&a, 2000);
    Check(seen && seen->mode == &b && seen->view.set == 177, "a press starts from the camera before it, also when he is on within that frame");
    Check(!foot.Before(&b, 2000) && !foot.Before(nullptr, 2000) && !foot.Before(&a, 1969) && !foot.Before(&a, 2121),
          "never from another player's, a later or an old one");
    foot.Drop();
    Check(!foot.Before(&a, 2000), "nor from before a menu");
    offered = {TerminalTap, 5, 45};
    hint.Follow(&a, 1850, false, read);
    Check(!hint.CutInTarget(&a, 1860, offered) && !hint.CutInTarget(&a, 1860, missed), "a terminal has none");

    offered = {Disabled, 0, 0, 6u, decima::CargoFitDenial{41, 7, 11}};
    Check(hint.Follow(&a, 2100, false, read) == None && !hint.cargo_denied(), "a single denial is insufficient");
    Check(hint.Follow(&a, 2150, false, read) == None && hint.cargo_denied(), "a cargo denial never asks the player to press X");
    offered.cargo_denial->owner = 42;
    Check(hint.Follow(&a, 2200, false, read) == None && !hint.cargo_denied(), "another owner requires a fresh confirmation");
    Check(hint.Follow(&a, 2250, false, read) == None && hint.cargo_denied(), "two samples for the new owner confirm the cue");
    offered.cargo_denial->target = 12;
    Check(hint.Follow(&a, 2300, false, read) == None && !hint.cargo_denied(), "another vehicle requires a fresh confirmation");
    Check(hint.Follow(&a, 2350, false, read) == None && hint.cargo_denied(), "the new vehicle can report its own cargo refusal");
    Check(hint.Follow(&a, 2500, false, read) == None && !hint.cargo_denied(), "a stale denial goes away");
}
