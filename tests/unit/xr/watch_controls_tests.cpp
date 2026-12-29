// Pass physical controller frames through the watch, gear wheel and body in session order.
#include "body_fixture.h"

#include "xr/gear_wheel.h"
#include "xr/watch_pages.h"

namespace {

using core::WristPage;

struct Reader {
    Game game;
    xr::BodyFeed body{game.Ask()};
    xr::ControllerFrame hands, applied;
    xr::WatchPages pages;
    xr::GearWheel gear;
    core::Pose head{{}, {0, 1.7f, 0}};
    std::uint64_t now = 100;
    bool watch = true;
    bool previous = true, next = true;

    explicit Reader(float rate) {
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{0, .70710678f, 0, .70710678f}, {-.09f, 1.7f, -.48f}}};
        hands.pose.right.grip = {true, true, {{}, {.18f, 1.3f, -.4f}}};
        std::string why;
        Check(body.Begin(now, 5000, why), "start with the watch raised");
        body.SetTurn(45, rate);
        for (int i = 0; i < 10; ++i) Step(0);
    }

    WristPage Step(float x, float y = 0, unsigned ms = 10) {
        now += ms;
        auto controls = hands;
        controls.input.right.stick_x = x;
        controls.input.right.stick_y = y;
        pages.Follow(watch && !gear.owns_stick(), previous, next, head, controls, now);
        gear.Follow(watch, controls, now, [](core::GearAction, unsigned, std::uint64_t) {
            core::GearList list;
            list.count = 1;
            list.rows[0].slot = 5;
            return std::optional(list);
        }, {}, pages.has_next());
        applied = controls;
        body.Send(Frame(now), controls, !pages.owns_stick() && !gear.owns_stick());
        return pages.page();
    }

    void Still() const {
        Check(Sent(game, "head").ends_with(" 0 0 0"), "the head must stay fixed / " + Sent(game, "head"));
        Check(Sent(game, "pad xr").ends_with(" 0 0 0 0"), "the watch leaves these neutral inputs unchanged / " + Sent(game, "pad xr"));
    }
};

void Pages(float rate) {
    for (int lost = 0; lost < 6; ++lost) {
        Reader r(rate);
        Check(r.Step(-.42f) == WristPage::None, "the approach to the page threshold is quiet");
        r.Still();
        Check(r.Step(-.76f) == WristPage::Previous, "a fresh leftward push requests the previous page");
        Check(r.Step(-1) == WristPage::None && r.Step(1) == WristPage::None, "a single push selects only once");
        r.Still();
        r.Step(0);
        Check(r.Step(1) == WristPage::Next, "a fresh rightward push requests the next page");
        r.Still();
        const auto before = r.hands;
        if (lost == 1) r.hands.pose.right.grip.tracked = false;
        if (lost == 2) r.hands.input.right.stick_inactive = true;
        if (lost == 3) r.hands.focused = false;
        if (lost == 4) r.hands.input.right.active = false;
        if (lost == 5) r.hands.pose.left.grip.tracked = false;
        r.watch = false;
        r.Step(lost > 0 && lost < 5 ? 0.f : 1.f);
        r.hands = before;
        r.Step(1);
        r.Step(1);
        r.Still();
        r.Step(0);
        r.Step(1);
        Check(Sent(r.game, "head").ends_with(rate ? " 0.9" : " 45"), "a new push after centering turns the camera");
    }
}

void Priorities(float rate) {
    Reader r(rate);
    r.hands.input.left.stick_x = .08f;
    r.Step(0);
    r.Step(-1);
    Check(r.applied.input.left.stick_x == .08f && Sent(r.game, "head").ends_with(" 0 0 0"),
          "a page leaves small left-stick movements intact without turning");
    r.hands.input.left.stick_x = 0;
    r.Step(0);
    r.Step(.26f, .27f);
    r.Step(.56f, .39f);
    r.Still();
    r.Step(0);
    for (const float y : {.2f, .4f}) {  // too far up for the page at first, so it does not turn
        r.Step(.27f, y);
        r.Step(.7f, y);
        r.Step(1, y);
        Check(!r.gear.open(), "with a next page a push to the right never opens the actions");
        r.Still();
        r.Step(0);
    }
    Check(r.Step(0, 1) == WristPage::None && r.gear.open(), "up still belongs to the equipment wheel");
    r.Step(0);
    r.Step(1);
    r.watch = false;
    r.Step(1);
    r.Step(1);
    r.Still();
    r.Step(0);
    r.hands.pose.right.grip.pose.position = {.14f, 1.66f, .07f};
    r.Step(1);
    Check(Buttons(r.game) & core::kScanButton, "the right ear gesture still scans");
    r.hands.pose.right.grip.pose.position = {.18f, 1.3f, -.4f};
    for (int i = 0; i < 22; ++i) r.Step(1);
    r.Still();
    r.Step(0);
    r.Step(1);
    Check(Sent(r.game, "head").ends_with(rate ? " 0.9" : " 45"), "scanner release also requires a fresh push");
}

}  // namespace

int main() {
    using namespace core::gun;
    const auto held_triggers = kLeftTrigger | kRightTrigger;
    Check(xr::WristGunPriority(kFirearm, held_triggers, false) && xr::WristGunPriority(kSight, 0, false) &&
          xr::WristGunPriority(kReloadRequest, 0, false) && xr::WristGunPriority(0, 0, true),
          "firearm triggers, aim and both native reload paths take priority over watch gestures");
    Check(!xr::WristGunPriority(0, held_triggers, false) && !xr::WristGunPriority(kFirearm, 0, false),
          "carrying cargo with both triggers or a resting firearm keeps the wrist available");
    const auto rules = [](bool action, bool on_gun, bool magazine, bool always, bool look) {
        const auto may = xr::WristMayShow(action, on_gun, magazine);
        return may.always == always && may.look == look;
    };
    Check(rules(false, false, false, true, true) && rules(true, false, false, true, false), "aiming with one hand leaves the wrist that always shows");
    Check(rules(false, true, false, false, false) && rules(true, true, false, false, false) && rules(false, false, true, false, false),
          "a left hand on the gun or with a magazine keeps its panel closed");
    const auto edge = xr::WristMayShow(false, false, false, true);
    Check(edge.always && !edge.look, "no look opens it while that hand is at an edge");
    for (float rate : {0.f, 90.f}) {
        Pages(rate);
        Priorities(rate);
    }
    Reader glance(0);
    glance.head.orientation = {0, .70710678f, 0, .70710678f};
    glance.Step(0);
    Check(glance.Step(1) == WristPage::None, "only a watch in view can take the stick");
    Reader drift(0);
    drift.Step(.42f);
    Check(drift.Step(.8f, 0, 190) == WristPage::None, "a pause cannot complete an unfinished selection");
    drift.Still();
    Reader walking(0);
    walking.hands.input.left.stick_y = .9f;
    walking.Step(0);
    Check(walking.Step(1) == WristPage::Next && Sent(walking.game, "pad xr").ends_with(" 0 32767 0 0"),
          "paging on the right stick preserves an intentional walk");
    Reader cargo(0);
    cargo.hands.input.left.trigger = cargo.hands.input.right.trigger = .72f;
    cargo.hands.input.left.squeeze = cargo.hands.input.right.squeeze = .91f;
    cargo.hands.input.left.stick_click = true;
    cargo.hands.input.left.stick_y = .9f;
    cargo.Step(0);
    Check(cargo.Step(1) == WristPage::Next, "a lateral page works with both hands carrying cargo");
    Check(cargo.applied.input.left.trigger == .72f && cargo.applied.input.right.trigger == .72f &&
          cargo.applied.input.left.squeeze == .91f && cargo.applied.input.right.squeeze == .91f &&
          cargo.applied.input.left.stick_click && cargo.applied.input.left.stick_y == .9f,
          "gestures must keep both triggers, both grips, walking and the sprint button intact");
    cargo.watch = false;
    cargo.Step(1);
    Check(cargo.applied.input.right.stick_x == 0, "an owned page gesture does not become a turn after interruption");
    cargo.Step(0);
    cargo.Step(1);
    Check(cargo.applied.input.right.stick_x == 1, "real recentering gives the stick back to the game");
    for (const float rate : {0.f, 90.f}) {
        Reader reverse(rate);
        reverse.Step(.42f);
        Check(reverse.Step(-1) == WristPage::None && reverse.applied.input.right.stick_x == 0,
              "a captured push that crosses to the other side cannot page without a real neutral sample");
        reverse.Step(0);
        Check(reverse.Step(-1) == WristPage::Previous, "a new push after a real neutral sample can page");
        Reader single(rate);
        single.previous = single.next = false;
        single.hands.input.left.trigger = single.hands.input.right.trigger = .8f;
        single.Step(0);
        Check(single.Step(1) == WristPage::None && single.applied.input.right.stick_x == 1,
              "an unknown or single-page list leaves the turn alone");
        Reader end(rate);
        end.next = false;
        end.Step(0);
        Check(end.Step(1) == WristPage::None && end.applied.input.right.stick_x == 0 && end.gear.open(),
              "to the right with no page there it opens the wheel's actions, and turns nobody");
        Reader begin(rate);
        begin.previous = false;
        begin.Step(0);
        Check(begin.Step(-1) == WristPage::None && begin.applied.input.right.stick_x == -1 && !begin.gear.open(),
              "to the left with no page there it is the turn's");
        Reader gap(rate);
        gap.Step(0);
        Check(gap.Step(1, 0, 200) == WristPage::None && gap.applied.input.right.stick_x == 1,
              "a stale neutral sample after a tracking gap cannot capture a newly held stick");
    }
}
