#include "gear_rig.h"

#include <string_view>

namespace {

// Eight items, slots 1 to 8 from the top clockwise, and a hand that points. Every frame is drawn.
struct Hand : Rig {
    explicit Hand(unsigned items = 8) {
        page.count = items;
        page.more = false;
        for (unsigned i = 0; i < items; ++i) page.rows[i] = {static_cast<std::uint8_t>(i + 1)};
        Step();
        Step(1);
        Frames(3);
        Check(wheel.open() && !wheel.selected(), "a wheel with no ray on it lights nothing");
        wheel.TakeTick();
    }
    xr::ControllerFrame Draw(float push = 0) {
        wheel.Drew();
        return Step(push);
    }
    void Frames(int count) { for (int i = 0; i < count; ++i) Draw(); }
    static xr::WheelPoint At(float item, float far = .7f) {  // from the middle of an item, in items
        const float turn = (item - 1) / 8 * 6.2831853f;
        return {far * std::sin(turn), -far * std::cos(turn)};
    }
    // The hand closes over `ms` and its ray goes from one place to the other meanwhile, as his does. Whether anything leaked.
    bool Close(float ms, xr::WheelPoint to, bool trigger = false) {
        const auto from = *ray;
        bool leaked = false;
        const auto press = [&](float value) { (trigger ? raw.input.right.trigger : raw.input.right.squeeze) = value; };
        for (float t = 0; t < ms + 60; t += 11) {
            const float u = std::min(t / ms, 1.f);
            press(.1f + .5f * t / ms > 1 ? 1 : .1f + .5f * t / ms);
            ray = xr::WheelPoint{from[0] + (to[0] - from[0]) * u, from[1] + (to[1] - from[1]) * u};
            const auto seen = Draw();
            leaked |= seen.input.right.squeeze > 0 || seen.input.right.trigger > 0;
        }
        return leaked;
    }
};

void Points() {
    for (const bool trigger : {false, true}) {
        for (const auto& [ms, turns] : {std::pair{34.f, .07f}, {67.f, .17f}}) {  // his middle one and his worst of ten, in metres on the wheel
            Hand h;
            h.ray = Hand::At(3);
            h.Frames(20);
            Check(h.wheel.selected() == 3 && h.wheel.ray() && h.wheel.TakeTick().amplitude > 0 && !h.wheel.TakeTick().amplitude,
                  "the item under the ray is lit, and felt once");
            Check(!h.Close(ms, {(*h.ray)[0], (*h.ray)[1] + turns / .252f}, trigger), "the closing hand presses nothing in the game");
            Check(h.chosen == 3 && !h.wheel.open() && !h.cancelled, "a hand that closes takes the item that it pointed at while it was open");
            Check(!h.Step(0, false, false, false).input.right.squeeze && !h.Step(0, false, false, false).input.right.trigger,
                  "a hand still closed around it fires nothing");
            h.raw.input.left.squeeze = 1;
            const auto both = h.Step(0, false, false, false);
            Check(both.input.left.squeeze == 1 && !both.input.right.squeeze && !h.wheel.owns_stick(), "the other hand is free at once");
            Check(h.wheel.fist() == (trigger ? 0.f : 1.f), "and the wheel says that this one still holds on");
            h.raw.input.left.squeeze = 0;
            h.raw.input.right.squeeze = h.raw.input.right.trigger = 0;
            h.Step(0, false, false, false);
            Check(!h.wheel.fist(), "until it opens");
            h.raw.input.right.trigger = 1;
            Check(h.Step(0, false, false, false).input.right.trigger == 1, "and the next pull is the gun's");
        }
    }
    Hand none;
    none.ray = Hand::At(3, .2f);
    none.Frames(5);
    Check(!none.wheel.selected(), "the middle has no item");
    none.Close(34, *none.ray);
    Check(!none.chosen && !none.wheel.open() && none.cancelled, "a hand that closes on none dismisses the wheel, as ever");

    Hand held;
    held.page.rows[2].equipped = true;
    held.ray = Hand::At(3);
    held.Frames(5);
    held.Close(34, *held.ray);
    Check(!held.chosen && !held.wheel.open(), "closing on the item in the hand only shuts the wheel");

    Hand half;
    half.ray = Hand::At(3);
    half.Frames(5);
    half.raw.input.right.squeeze = .4f;
    half.Frames(30);
    Check(half.wheel.open() && !half.chosen, "fingers that rest on the grip choose nothing");
    half.raw.input.right.squeeze = 0;
    half.ray = Hand::At(5);
    half.Frames(3);
    Check(half.wheel.selected() == 5, "and the ray goes on");

    Hand edge;
    edge.ray = Hand::At(3);
    edge.Frames(3);
    for (int i = 0; i < 40; ++i) {
        edge.ray = Hand::At(i % 2 ? 3.45f : 3.55f);
        edge.Frames(1);
        Check(edge.wheel.selected() == 3, "a ray that shakes on the edge stays on its item");
    }
    edge.ray = Hand::At(3.8f);
    edge.Frames(1);
    Check(edge.wheel.selected() == 4, "and goes on past it");

    Hand stick;
    stick.ray = Hand::At(3);
    stick.Frames(5);
    stick.Draw(-1);
    stick.Frames(5);
    Check(stick.wheel.selected() == 5, "the stick's choice stays while the ray rests where it was");
    stick.Step(0, false, true);
    stick.Step();
    Check(stick.chosen == 5, "and Y takes it");

    // The hand that tilts the stick holds the ray too. On 22 December, with his wrist up, his ray went another 5 degrees in the
    // second after the stick was let go, 9 in quick pairs of flicks and up to 21 as the hand went down: 0.45, 0.8 and 1.8 of the wheel.
    for (const float from : {3.f, 6.4f, 0.f}) {  // on an item, near an edge, and beside the wheel
        for (const float drift : {.45f, .8f, 1.8f}) {
            Hand rests;
            const xr::WheelPoint start = from > 0 ? Hand::At(from) : xr::WheelPoint{1.3f, 0};
            rests.ray = start;
            rests.Frames(5);
            rests.Draw(-1);
            rests.Draw(-1);
            for (int i = 1; i <= 90; ++i) {
                rests.ray = xr::WheelPoint{start[0] - drift * static_cast<float>(i) / 90, start[1] + .1f * std::sin(static_cast<float>(i))};
                rests.Frames(1);
                Check(rests.wheel.selected() == 5 && !rests.wheel.ray(), "a hand at rest takes nothing from the stick");
            }
            rests.Step(0, false, true);
            rests.Step();
            Check(rests.chosen == 5, "and Y gets what the stick chose");
        }
    }
    Hand both;  // the stick goes on from item to item while the ray stands on another one
    both.ray = Hand::At(2);
    both.Frames(5);
    for (const float push : {-1.f, 1.f, -1.f}) {
        for (int i = 0; i < 3; ++i) {
            both.Draw(push);
            Check(both.wheel.selected() == (push < 0 ? 5u : 1u), "while the stick is pushed it alone chooses");
        }
        both.Frames(3);
        Check(both.wheel.selected() == (push < 0 ? 5u : 1u), "and after it too");
    }
    both.Close(34, *both.ray);
    Check(both.chosen == 5 && !both.wheel.open() && !both.cancelled, "a hand that closes then takes what the stick lit, and not what it points at");
    for (const bool trigger : {false, true}) {
        for (const float slip : {-1.f, 1.f}) {  // the stick is still pushed, and his thumb may slip to another item as his fingers close
            Hand slips;
            slips.ray = Hand::At(2);
            slips.Frames(5);
            slips.Draw(-1);
            slips.Draw(-1);
            auto& press = trigger ? slips.raw.input.right.trigger : slips.raw.input.right.squeeze;
            press = .4f;
            slips.Draw(slip);
            slips.Draw(slip);
            Check(slips.wheel.open() && slips.wheel.selected() == 5, "the stick lights nothing for a closing hand");
            press = 1;
            slips.Draw(slip);
            Check(slips.chosen == 5 && !slips.wheel.open() && !slips.cancelled, "it takes the item that was lit as it began to close");
        }
    }
    Hand bumped;  // the same for an item that the ray lit
    bumped.ray = Hand::At(3);
    bumped.Frames(5);
    bumped.raw.input.right.squeeze = .4f;
    bumped.Draw(-1);
    bumped.raw.input.right.squeeze = 1;
    bumped.Draw(-1);
    Check(bumped.chosen == 3 && !bumped.wheel.open() && !bumped.cancelled, "a stick that is bumped meanwhile spoils nothing");
    both.raw.input.right.squeeze = 0;
    both.Frames(3);
    both.Draw(1);
    both.Frames(3);
    Check(both.wheel.open() && both.wheel.selected() == 2, "and the next wheel can be pointed at again");

    Hand lowered;
    lowered.ray = Hand::At(3);
    lowered.Frames(5);
    lowered.raw.input.right.squeeze = 1;
    lowered.Step(0, false, false, false);
    Check(!lowered.chosen && !lowered.wheel.open(), "with the wrist gone a fist takes nothing");
}

// An item that he has none of: a grenade, whose place in the wheel stays when the last one is thrown.
void NoneLeft() {
    for (const bool trigger : {false, true}) {
        Hand h;
        h.page.rows[2].empty = true;
        h.ray = Hand::At(3);
        h.Frames(5);
        Check(h.wheel.selected() == 3, "it is lit, so the wheel can say that it is empty");
        Check(!h.Close(34, *h.ray, trigger) && !h.chosen && h.wheel.open() && !h.cancelled, "a hand that closes on it takes nothing and leaves the wheel");
        h.raw.input.right.squeeze = h.raw.input.right.trigger = 0;
        h.ray = Hand::At(4);
        h.Frames(5);
        h.Close(34, *h.ray, trigger);
        Check(h.chosen == 4, "and the next one it closes on is taken");
    }
    Hand y;
    y.page.rows[4].empty = true;
    y.Draw(-1);
    y.Frames(3);
    const auto press = [&](float push, bool down) { y.wheel.Drew(); y.Step(push, false, down); };
    for (int i = 0; i < 5; ++i) press(0, true);
    press(0, false);
    Check(y.wheel.open() && !y.chosen && y.wheel.selected() == 5, "nor does Y take it");
    press(0, true);
    press(1, true);
    press(0, true);
    press(0, false);
    Check(y.wheel.open() && !y.chosen && y.wheel.selected() == 1, "and a Y still held from it takes no other");
    press(0, true);
    press(0, false);
    Check(y.chosen == 1, "a fresh one does");
    Hand held;
    held.page.rows[2].empty = held.page.rows[2].equipped = true;
    held.ray = Hand::At(3);
    held.Frames(5);
    held.Close(34, *held.ray);
    Check(!held.chosen && !held.wheel.open(), "the one in the hand shuts the wheel, empty or not");
}

void Walks() {
    struct Push { float x, y, walk_x, walk_y; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_gear_sticks.inl"
    const auto& pushes = his;
#else
    // Open the weapon wheel with a raised wrist, both walking and still.
    constexpr Push pushes[]{{0, 1, 0, .85f}, {-.1f, .9f, .2f, .75f}, {0, 1, 0, 0}};
#endif
    const auto open = [](Rig& r, const Push& push) {
        r.raw.input.left.stick_x = push.walk_x, r.raw.input.left.stick_y = push.walk_y;
        r.Step();
        r.raw.input.right.stick_x = push.x;
        const auto sent = r.Step(push.y);
        r.raw.input.right.stick_x = 0;
        Check(sent.input.left.stick_x == push.walk_x && sent.input.left.stick_y == push.walk_y, "the walk goes on as the wheel opens");
        return r.wheel.open();
    };
    for (const auto& push : pushes) {
        Rig r;
        Check(open(r, push), "an upward push opens the wheel, walking or not");
    }
    for (const Push& aside : {Push{.65f, .65f, 0, .9f}, Push{-.8f, .55f, 0, 0}, Push{-1, .1f, 0, .9f}}) {
        Rig r;
        Check(!open(r, aside), "a push that leans to the side is a page or a turn");
    }
    for (const Push& right : {Push{1, .1f, 0, .9f}, Push{.8f, -.5f, 0, 0}, Push{.9f, .6f, 0, 0}}) {
        Rig r;
        Check(open(r, right) && r.opened_on == core::SlotOfOpen(core::GearTab::Actions), "a push to the right opens the actions");
    }
    // It turns nobody on the way there, nor after a lowered wrist, until the stick has been let go. Without the watch it does.
    Rig slow;
    slow.Step();
    for (const float x : {.35f, .5f, .6f}) {
        slow.raw.input.right.stick_x = x;
        Check(!slow.Step().input.right.stick_x && !slow.wheel.open(), "a push on its way to the actions does not turn him");
    }
    Check(!slow.Step(0, false, false, false).input.right.stick_x, "nor once the wrist is down");
    slow.raw.input.right.stick_x = 0;
    slow.Step(0, false, false, false);
    slow.raw.input.right.stick_x = 1;
    Check(slow.Step(0, false, false, false).input.right.stick_x == 1 && !slow.wheel.open(), "the next one without the watch turns him");
    Check(slow.Step().input.right.stick_x == 1 && !slow.wheel.open(), "and goes on as the watch comes into view");
    Hand h;
    h.raw.input.left.stick_y = .8f;
    h.ray = Hand::At(3);
    for (int i = 0; i < 60; ++i) {
        h.raw.input.left.stick_x = .4f * std::sin(static_cast<float>(i) / 9);
        const auto sent = h.Draw();
        Check(h.wheel.open() && sent.input.left.stick_y == .8f && sent.input.left.stick_x == h.raw.input.left.stick_x, "he walks on with the wheel open");
    }
    h.Close(34, *h.ray);
    Check(h.chosen == 3 && !h.cancelled, "and takes an item as he walks");
}

// The line of light from the right hand: wherever it meets the wheel, until the stick chooses, the hand closes or the wheel is gone.
void Line() {
    Hand h;
    h.Frames(5);
    Check(!h.wheel.line(), "no line for a hand that points elsewhere");
    for (const auto at : {xr::WheelPoint{0, 0}, xr::WheelPoint{.1f, -.2f}, Hand::At(3)}) {
        h.ray = at;
        h.Frames(3);
        Check(h.wheel.line() == at, "it ends where the hand points, in the middle too");
    }
    h.ray = xr::WheelPoint{.9f, .9f};
    h.Frames(3);
    Check(!h.wheel.line(), "and not in a corner past the rim");
    h.ray = Hand::At(3);
    h.Frames(3);
    h.Step(0, false, true);
    h.Frames(3);
    Check(!h.wheel.open() && !h.wheel.line(), "it goes with the wheel");
    Hand stick;
    stick.ray = Hand::At(2);
    stick.Frames(5);
    stick.Draw(-1);
    stick.Draw(-1);
    stick.Frames(3);
    Check(stick.wheel.open() && !stick.wheel.line(), "and once the stick has chosen the hand has no say, and no line");
}

// His game draws a slow frame as he turns and as a place loads: the next sample of his hand comes that much later.
void SlowFrames() {
    Check(core::WheelGoesOn(1000, 1005) && core::WheelGoesOn(1120, 1000) && core::WheelGoesOn(1290, 1000) && !core::WheelGoesOn(1400, 1000),
          "both sides of the wheel wait for the same gap");
    for (const unsigned gap : {120u, 290u}) {
        const auto points = [&] {
            Hand h;
            h.ray = Hand::At(3);
            h.Frames(10);
            return h;
        };
        const auto slow = [&](Hand& h) { h.now += gap - 11, h.Frames(1); };
        const auto takes = [](Hand& h, const char* why) {
            h.raw.input.right.squeeze = 1;
            h.Frames(3);
            Check(h.chosen == 3 && !h.wheel.open() && !h.cancelled, why);
        };
        Hand before = points();
        slow(before);
        Check(before.wheel.open() && before.wheel.selected() == 3, "a slow frame leaves the wheel and its item");
        takes(before, "one between the pointing and the closing hand loses nothing");

        Hand during = points();
        during.raw.input.right.squeeze = .3f;
        during.Frames(1);
        during.raw.input.right.squeeze = .7f;
        slow(during);
        takes(during, "nor does one while the hand closes");

        Hand whole = points();
        whole.raw.input.right.squeeze = 1;
        slow(whole);
        takes(whole, "nor one that hides the whole closing");

        Hand waits = points();
        waits.busy = true;
        takes(waits, "the choice waits for the game");
        slow(waits);
        Check(!waits.cancelled, "and a slow frame does not take it back");

        Hand stick;
        stick.Draw(-1);
        stick.Frames(3);
        stick.wheel.Drew();
        stick.Step(0, false, true);
        stick.wheel.Drew();
        stick.now += gap - 11;
        stick.Step();
        Check(stick.chosen == 5, "a short press of Y takes the stick's choice, also when the frame of its end is slow");

        Hand lost = points();
        lost.raw.pose.right.grip.tracked = false;
        lost.raw.input.right.squeeze = 1;
        slow(lost);
        Check(!lost.chosen && !lost.wheel.open() && lost.cancelled, "a hand that is lost shuts the wheel at once");

        Hand away = points();
        away.raw.input.right.squeeze = 1;
        away.wheel.Drew();
        away.now += gap - 11;
        away.Step(0, false, false, false);
        Check(!away.chosen && !away.wheel.open(), "and so does a wrist that went away meanwhile");
    }
    Rig opens;
    opens.Step();
    opens.mute = true;
    opens.Step(1);
    opens.now += 230;
    opens.Step();
    opens.mute = false;
    opens.Step();
    Check(opens.wheel.open() && opens.wheel.rows(), "a slow frame as it opens leaves it open until the game names the items");
    Hand hole;
    hole.ray = Hand::At(3);
    hole.Frames(10);
    hole.raw.input.right.squeeze = 1;
    hole.now += 400;
    hole.Frames(2);
    Check(!hole.chosen && !hole.wheel.open() && hole.cancelled, "after a longer hole nobody knows what the hand did");
    Hand unseen;
    unseen.ray = Hand::At(3);
    unseen.Frames(10);
    for (int i = 0; i < 15; ++i) unseen.Step();
    unseen.raw.input.right.squeeze = 1;
    unseen.Step();
    Check(!unseen.chosen, "and an item that was no longer drawn is not taken");
}

void Ray() {
    xr::ControllerFrame frame;
    auto& aim = frame.pose.right.aim;
    const std::optional<core::Pose> wheel{{{}, {0, 1.5f, -1.2f}}};
    aim.pose = {{}, {.1f, 1.45f, 0}};
    aim.valid = true;
    Check(!xr::RayOnWheel(wheel, frame, .5f), "a hand that is not tracked points at nothing");
    aim.tracked = true;
    const auto at = xr::RayOnWheel(wheel, frame, .5f);
    Check(at && std::abs((*at)[0] - .4f) < 1e-4f && std::abs((*at)[1] - .2f) < 1e-4f, "a ray 10 cm right of the middle and 5 under it");
    Check(!xr::RayOnWheel(std::nullopt, frame, .5f), "no wheel, no point");
    aim.pose.position.x = .4f;
    Check(!xr::RayOnWheel(wheel, frame, .5f), "past its edge");
}

// Down opens the tools, after the stick was centred; while the wrist is watched it never reaches the game's crouch.
void DownOpensTools() {
    Rig r;
    r.page = {};
    r.page.tab = core::GearTab::Tools;
    r.page.count = 1;
    r.page.rows[0] = {18, core::Gear::Ladder};
    r.Step(-1);
    r.Step(-1);
    Check(!r.wheel.open(), "a stick that was never centred opens nothing");
    r.Step();
    const auto swallowed = r.Step(-.5f);
    Check(swallowed.input.right.stick_y == 0 && !r.wheel.open(), "down is kept from the game's crouch while the wrist is watched");
    r.Step();
    r.Step(-1);
    Check(r.wheel.open() && r.opened_on == 1, "down after centring opens the wheel on the tools");
    Rig w;
    w.Step();
    w.Step(1);
    Check(w.wheel.open() && w.opened_on == 0, "up still opens the weapons");
    // A hand lost from view while down was held cannot keep the crouch dead.
    Rig l;
    l.Step();
    l.Step(-.5f);
    l.raw.pose.left.grip.tracked = false;
    l.Step();
    l.raw.pose.left.grip.tracked = true;
    Check(l.Step(-.5f, false, false, false).input.right.stick_y == -.5f, "a lost hand does not keep down from the crouch after the stick centred");
    Rig n;
    n.Step();
    const auto crouch = n.Step(-.5f, false, false, false);
    Check(crouch.input.right.stick_y == -.5f && !n.wheel.open(), "with the wrist not watched down is the game's own");
}

// X on an item of the tools carries it. Beside every item, and in the weapons, X is what it was.
void Carries() {
    const auto tools = [](Hand& h) {
        h.page.tab = core::GearTab::Tools;
        h.page.more = true;
        for (auto& row : h.page.rows) row.takes = row.slot != 5;
        h.ray = Hand::At(3);
        h.Frames(5);
    };
    const auto press = [](Hand& h, int frames = 12) {
        bool leaked = false;
        for (int i = 0; i < frames; ++i) {
            h.wheel.Drew();
            leaked |= h.Step(0, true).input.left.primary;
        }
        return leaked;
    };
    Hand h;
    tools(h);
    h.busy = true;
    Check(!press(h) && h.taken == 3 && !h.chosen && !h.pages && !h.wheel.open(), "X carries the item under the ray, and closes the wheel");
    Check(!h.cancelled, "an X still held does not take the request back before the game has read it");
    h.busy = false;
    h.taken = 0;
    Check(!press(h, 3) && !h.taken, "and asks once");
    h.Step(0, false, false, false);
    Check(h.Step(0, true, false, false).input.left.primary, "the next press of X is the game's");
    Hand middle;
    tools(middle);
    middle.ray = Hand::At(3, .1f);
    middle.Frames(3);
    press(middle, 3);
    Check(!middle.taken && middle.pages == 1 && middle.wheel.open(), "with the ray beside every item X turns the page");
    Hand loose;
    tools(loose);
    loose.ray = Hand::At(5);
    loose.Frames(3);
    press(loose, 3);
    Check(!loose.taken && loose.pages == 1, "an item that the game does not let him carry leaves X as it was");
    Hand weapons;
    tools(weapons);
    weapons.page.tab = core::GearTab::Weapons;
    weapons.Frames(3);
    press(weapons, 3);
    Check(!weapons.taken && weapons.pages == 1, "in the weapons X turns the page");
    Hand stick;
    tools(stick);
    stick.ray.reset();
    stick.Frames(3);
    stick.Draw(1);
    stick.Draw(1);
    stick.wheel.Drew();
    stick.Step(1, true);
    Check(stick.taken == 1 && !stick.wheel.open(), "X with the stick on an item carries that one");
}

// His two presses of 23 December 2026, on a wheel of the tools with one page (16:04 and 22:40 of the recording): the wheel went away
// with nothing in the hand. At 16:04 the ray was well on an item, at 22:40 it was past the rim.
void NoSilentX() {
    const auto tools = [](Hand& h, xr::WheelPoint ray) {
        h.page.tab = core::GearTab::Tools;
        for (auto& row : h.page.rows) row.takes = row.slot != 5;
        h.ray = ray;
        h.Frames(5);
    };
    const auto press = [](Hand& h) {
        bool leaked = false;
        for (int i = 0; i < 9; ++i) {
            h.wheel.Drew();
            leaked |= h.Step(0, true).input.left.primary;
        }
        h.Draw();
        return leaked;
    };
    const auto says = [](Hand& h, const char* word) {
        const auto* note = h.wheel.TakeNote();
        return note && std::string_view(note).find(word) != std::string_view::npos && !h.wheel.TakeNote();
    };
    Hand on;
    tools(on, {.62f, .33f});
    Check(!press(on) && on.taken == 4 && !on.wheel.open() && !on.wheel.TakeNote(), "an item under the ray is carried");
    Hand past;
    tools(past, {1.17f, .32f});
    Check(past.wheel.selected() == 3 && !past.wheel.ray() && !past.wheel.line(), "an item reaches a little past the rim, where nothing is drawn");
    Check(!press(past) && past.taken == 3, "and X carries it");
    Hand left;
    tools(left, Hand::At(3));
    left.ray.reset();
    left.Frames(5);
    Check(left.wheel.selected() == 3 && !press(left) && left.taken == 3, "the wheel still offers X for the lit item after the ray has gone");
    Hand none;
    tools(none, {0, 1.6f});
    Check(!none.wheel.selected() && !press(none) && !none.taken && none.wheel.open() && !none.cancelled && says(none, "no item lit"),
          "an X with nothing lit leaves the wheel, and says why");
    none.ray = Hand::At(2);
    none.Frames(3);
    Check(!press(none) && none.taken == 2, "and the next one carries");
    Hand kept;
    tools(kept, Hand::At(5));
    Check(!press(kept) && !kept.taken && kept.wheel.open() && says(kept, "does not let him"), "so does one on an item that has to stay");
    kept.page.in_hand = true;
    kept.Frames(2);
    Check(!press(kept) && kept.wheel.open() && says(kept, "in the hand"), "or with the hand not empty");
    Hand weapons;
    weapons.page.tab = core::GearTab::Weapons;
    weapons.ray = Hand::At(3);
    weapons.Frames(5);
    Check(!press(weapons) && weapons.wheel.open() && !weapons.chosen && !weapons.taken && says(weapons, "no other page"), "and one in the weapons");
    Hand early;
    tools(early, Hand::At(3));
    early.ray = Hand::At(2);
    early.Step();
    early.Step(0, true);
    Check(!early.taken && early.wheel.open(), "an X in the frame in which the item lights waits for its picture");
    early.wheel.Drew();
    early.Step(0, true);
    Check(early.taken == 2 && !early.wheel.open(), "and then carries it");
}

// The canteen is no item of the game's own wheel: choosing it asks the game for nothing.
void Canteen() {
    core::GearList list;
    core::AddCanteen(list, 60, false);
    Check(!list.count, "a list that the game has not given yet has none");
    list.tab = core::GearTab::Weapons;
    core::AddCanteen(list, 60, false);
    Check(!list.count, "nor have the weapons");
    list.tab = core::GearTab::Tools;
    list.count = 7;
    core::AddCanteen(list, 60, false);
    Check(list.count == 8 && !list.more && list.rows[7].slot == core::kCanteenSlot && list.rows[7].kind == core::Gear::Canteen &&
          list.rows[7].water == 60 && !list.rows[7].empty, "it is the last of the tools");
    core::AddCanteen(list, 60, false);
    Check(list.count == 8 && list.more, "on a page of its own after a full one");
    core::AddCanteen(list, 60, false);
    Check(list.count == 8 && list.more, "and never before the last page");

    const auto wheel = [](bool empty) {
        Hand h(7);
        h.page.tab = core::GearTab::Tools;
        core::AddCanteen(h.page, empty ? 0 : 60, empty);
        h.ray = Hand::At(8);
        h.Frames(5);
        Check(h.wheel.selected() == core::kCanteenSlot, "it lights like any item");
        return h;
    };
    Hand closes = wheel(false);
    Check(!closes.Close(34, *closes.ray) && !closes.wheel.open() && !closes.chosen && closes.cancelled && closes.wheel.TakeCanteen() &&
          !closes.wheel.TakeCanteen(), "a hand that closes on it has it, once, and the game hears of no choice");
    closes.raw.input.right.squeeze = 0;
    closes.Step(0, false, false, false);
    closes.raw.input.right.squeeze = 1;
    Check(closes.Step(0, false, false, false).input.right.squeeze == 1, "and the next grip is the game's");
    for (const bool x : {false, true}) {
        Hand press = wheel(false);
        press.wheel.Drew();
        press.Step(0, x, !x);
        press.wheel.Drew();
        press.Step();
        Check(press.wheel.TakeCanteen() && !press.wheel.open() && !press.chosen && !press.taken, "Y and X give it as well");
    }
    Hand dry = wheel(true);
    Check(!dry.Close(34, *dry.ray) && dry.wheel.open() && !dry.wheel.TakeCanteen(), "an empty one is not given, and the wheel stays");
    dry.raw.input.right.squeeze = 0;
    dry.Frames(3);
    dry.wheel.Drew();
    dry.Step(0, true);
    Check(dry.wheel.open() && !dry.wheel.TakeCanteen() && std::string_view(dry.wheel.TakeNote()).find("nothing is left") != std::string_view::npos,
          "also not by X, which says so");
}

void Tabs() {
    Rig r;
    r.page = {};
    r.page.tab = core::GearTab::Weapons;
    r.Step();
    r.Step(1);
    Check(r.wheel.open() && r.wheel.rows()->count == 0, "an empty weapons tab remains navigable");
    r.Step();
    r.wheel.Drew();
    r.raw.input.right.primary = true;
    const auto switched = r.Step();
    Check(r.switches == 1 && !switched.input.right.primary && r.wheel.open() &&
          r.wheel.rows()->tab == core::GearTab::Tools && !r.wheel.selected(), "A switches the tab and clears the selection");
    r.wheel.Drew();
    Check(!r.Step().input.right.primary && r.switches == 1, "a held A neither paginates nor leaks to pickup");
    Check(!r.Step(0, false, false, false).input.right.primary, "a held A remains muted after lowering the wrist");
    r.raw.input.right.primary = false;
    r.Step(0, false, false, false);
    r.raw.input.right.primary = true;
    Check(r.Step(0, false, false, false).input.right.primary, "a fresh world press belongs to pickup");

    Rig s;
    s.page.tab = core::GearTab::Weapons;
    s.Open();
    s.wheel.Drew();
    s.raw.input.right.primary = true;
    s.Step();
    s.raw.input.right.primary = false;
    s.Step();
    s.Step(1);
    s.wheel.Drew();
    s.Step(0, false, true);
    s.Step();
    Check(s.chosen == 18, "Y confirms a fresh rendered tool highlight");
}

// X in the frame in which his hand closes on the lit item, whether the ray or the stick lit it.
void PageAsItCloses() {
    Rig r;
    r.Open();
    r.wheel.Drew();
    r.raw.input.right.trigger = 1;
    const auto sent = r.Step(0, true);
    Check(r.pages == 1 && !r.chosen && r.wheel.open() && !r.wheel.selected(), "the page turns, and nothing on the one before is taken");
    Check(!sent.input.left.primary && !sent.input.right.trigger, "neither button reaches the game");
    for (const float push : {0.f, -1.f, -1.f, 0.f}) {
        r.wheel.Drew();
        Check(!r.Step(push).input.right.trigger && r.wheel.open() && !r.wheel.selected() && !r.chosen,
              "the hand that is still closed takes nothing on the new page, also by the stick");
    }
    r.raw.input.right.trigger = 0;
    for (const float push : {0.f, -1.f}) r.wheel.Drew(), r.Step(push);
    r.wheel.Drew();
    r.raw.input.right.trigger = 1;
    r.Step();
    Check(r.chosen == 95 && !r.wheel.open(), "once it has opened it does");
}
}  // namespace

int main() {
    Points();
    NoneLeft();
    Walks();
    Line();
    SlowFrames();
    Ray();
    Tabs();
    PageAsItCloses();
    Carries();
    NoSilentX();
    Canteen();
    DownOpensTools();
    Rig r;
    r.Open();
    r.wheel.Drew();
    auto page = r.Step(0, true);
    Check(!page.input.left.primary && r.wheel.open() && !r.wheel.selected() && !r.chosen,
          "X at centre on a visible wheel pages without closing, interacting, or equipping");
    for (int i = 0; i < 20; ++i) {
        r.wheel.Drew();
        Check(!r.Step(0, true).input.left.primary && r.pages == 1, "holding X only pages once");
    }
    r.Step();
    r.Step(-1);
    r.wheel.Drew();
    Check(r.wheel.selected() == 95, "the lower item on the last page is highlighted");
    r.Step(0, false, true);
    r.Step();
    Check(r.chosen == 95 && !r.wheel.open(), "fresh Y confirms the later slot");

    for (int edge = 0; edge < 7; ++edge) {
        Rig test;
        test.Open();
        if (edge != 0) test.wheel.Drew();
        if (edge == 1) test.now += 350;
        if (edge == 2) test.raw.input.left.primary_inactive = true;
        if (edge == 3) test.raw.pose.right.grip.tracked = false;
        auto cancelled = test.Step(edge == 4 ? 1.f : 0.f, true, edge == 5, edge != 6);
        Check(!test.pages && !test.chosen && !test.wheel.open(), "require a shown page and uncontested fresh X");
        Check(!cancelled.input.left.primary && !cancelled.input.left.secondary, "no interaction or draw at cancellation");
        test.raw.input.left.primary_inactive = false;
        test.raw.pose.right.grip.tracked = true;
        Check(!test.Step(0, true, false, false).input.left.primary, "X remains consumed after dismissal");
        test.Step(0, false, false, false);
        Check(test.Step(0, true, false, false).input.left.primary, "a new interaction after release is respected");
    }

    Rig delayed;
    delayed.Open();
    delayed.wheel.Drew();
    delayed.delayed = true;
    delayed.Step(0, true);
    for (int i = 0; i < 6; ++i) delayed.Step(0, true);
    Check(delayed.wheel.open() && !delayed.wheel.rows() && !delayed.wheel.selected(), "a page in flight has no old selection");
    delayed.delayed = false;
    delayed.Step();
    delayed.wheel.Drew();
    delayed.Step(0, true);
    Check(delayed.pages == 2 && delayed.wheel.rows()->page == 0, "the last page wraps to the first");
    delayed.Step();
    delayed.Step(-1);
    delayed.Step(0, false, true);
    delayed.Step();
    Check(!delayed.chosen, "the earlier page's drawn receipt cannot confirm a new highlight");

    Rig missing;
    missing.raw.input.left.primary_inactive = true;
    missing.Open();
    missing.wheel.Drew();
    missing.Step(0, false, true);
    missing.Step();
    Check(missing.chosen == 3 && !missing.pages, "an unbound X does not take away the original wheel and Y selection");

    Rig rebound;
    rebound.Open();
    rebound.wheel.Drew();
    rebound.raw.input.left.primary_inactive = true;
    rebound.Step();
    rebound.raw.input.left.primary_inactive = false;
    const auto held = rebound.Step(0, true);
    Check(!rebound.pages && !held.input.left.primary, "a held X that reconnects cannot advance or interact");
}
