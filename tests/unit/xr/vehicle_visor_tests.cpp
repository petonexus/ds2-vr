// Physical X shares the dismount button. Only a fresh tap in the full visor may send a short marker press.
#include "vehicle_player.h"
#include "xr/menu_button.h"

namespace {

using enum xr::RideVisor;
constexpr auto carrier = R"({"ok": true, "weapon": false, "vehicle": false, "carrier": true})";

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "vehicle visor: %s\n", why);
    ++failures;
}

void Raise(Player& p, const char* ride) {
    p.hands.pose.left.grip.pose.position = {-.14f, 1.66f, .07f};
    for (int i = 0; i < 25; ++i) p.Send(ride);
    Check(p.feed.ride_visor() == Hidden, "the hand without Grip shows no visor");
    p.hands.input.left.squeeze = 1;
    for (int i = 0; i < 25; ++i) p.Send(ride);
}

bool offered = true;
unsigned attempts = 0;
bool Offer(bool first) {
    if (first) ++attempts;
    return offered;
}

void WalkingMark() {
    Player p(walking);
    p.feed.SetCompassMark(Offer);
    Raise(p, walking);
    Check(p.feed.shows_interface(), "the walking compass is visible");
    auto& right = p.hands.input.right;
    constexpr auto tap = "0 0 0 0 16384 0 0", up = "0 0 0 0";
    right.trigger = .2f;
    p.Step(walking, up);  // the first part of the pull does not press a strap
    right.trigger = .8f;
    for (int i = 0; i < 32; ++i) p.Step(walking, i * 16 < 150 ? tap : up);
    Check(attempts == 1, "one marker for one pull");
    right.trigger = 0;
    p.Step(walking, up);
    offered = false;
    right.trigger = 1;
    p.Step(walking, up);
    offered = true;
    p.Step(walking, up);
    Check(attempts == 2, "a refused pull never retries itself");
    right.trigger = 0;
    p.Step(walking, up);
    right.trigger = 1;
    p.Step(walking, tap);
    offered = false;
    p.Step(walking, up);  // the offer changed while X was still high
    offered = true;
    p.hands.input.left.squeeze = 0;
    p.feed.SetCompassMark(nullptr);
    p.Step(walking, up);
    p.feed.Hold(true);
    right.trigger = 0;
    p.Step(walking, up);  // frozen panel input is not a release
    p.feed.Hold(false);
    right.trigger = 1;
    p.Step(walking, up);
    right.trigger_inactive = true;
    p.Step(walking, up);
    right.trigger_inactive = false;
    p.Step(walking, up);  // a missing binding cannot release the trigger
    right.trigger = 0;
    p.Step(walking, up);
    right.trigger = 1;
    p.Step(walking, "0 0 0 0 0 0 255");
    Check(attempts == 3, "the next pull outside the visor is native");
}

void RepeatedCompassTick() {
    constexpr auto stale = R"({"ok": false, "stale": true})";
    constexpr auto tap = "0 0 0 0 16384 0 0", up = "0 0 0 0";
    const auto before = attempts;
    Player p(walking);
    Raise(p, walking);
    p.feed.SetCompassMark(Offer);
    p.Step(walking, up);
    p.hands.input.right.trigger = .8f;
    p.tick -= 16;
    p.Step(stale, up);
    Check(attempts == before, "the duplicate does not mark or start a native pull");
    p.Step(walking, tap);
    Check(attempts == before + 1, "the next fresh walking report can take the same pull");
    p.tick -= 16;
    p.Send(stale);
    p.Step(walking, tap);
    for (int i = 0; i < 16; ++i) p.Send(walking);
    Check(attempts == before + 1 && p.pad.ends_with(" 0 0 0 0"), "a duplicate neither cancels nor repeats the tap");

    for (int stop = 0; stop < 4; ++stop) {
        Player q(walking);
        Raise(q, walking);
        q.feed.SetCompassMark(Offer);
        q.Step(walking, up);
        q.hands.input.right.trigger = .8f;
        if (stop == 0) q.hands.input.left.menu = true;
        if (stop == 1) q.hands.pose.right.grip.tracked = false;
        if (stop == 2) q.feed.Hold(true);
        q.tick -= 16;
        q.Send(stale);
        q.hands.input.left.menu = false;
        q.hands.pose.right.grip.tracked = true;
        q.feed.Hold(false);
        q.Send(stop == 3 ? aiming : walking);
        Check(attempts == before + 1 && q.pad.find(" 16384 ") == q.pad.npos, "interrupted or occupied hands cannot defer a mark");
        if (stop == 3) Check(q.pad.ends_with(" 204"), "a weapon on the next accepted frame gets its trigger");
    }
}

void WalkingProtection() {
    constexpr auto cargo = R"({"ok": true, "vehicle": false, "weapon": false, "hands": ["free", "cargo"], "near": [false, false]})";
    constexpr auto tool = R"({"ok": true, "vehicle": false, "weapon": true, "builder": 5, "near": [false, false]})";
    constexpr auto busy = R"({"ok": true, "vehicle": false, "weapon": false, "hands": ["free", "free"], "near": [false, false], "offered": [true, false]})";
    const auto before = attempts;
    for (const char* reply : {aiming, cargo, tool, busy, motorcycle, coffin, carrier, R"({"ok": false})"}) {
        Player p(walking);
        Raise(p, walking);
        p.feed.SetCompassMark(Offer);
        p.Send(walking);
        p.hands.input.right.trigger = .8f;
        p.Send(reply);
        Check(attempts == before && p.pad.find(" 16384 ") == p.pad.npos, "this frame's weapon, ride or item wins");
        if (reply == aiming || reply == cargo || reply == motorcycle)
            Check(p.pad.ends_with(" 204"), "the game gets the original trigger");
    }
    for (int mode = 0; mode < 8; ++mode) {
        Player p(walking);
        Raise(p, walking);
        p.feed.SetCompassMark(Offer);
        p.Send(walking);
        auto& right = p.hands.input.right;
        if (mode == 0) p.feed.OnMenu(core::MenuStick::List);
        if (mode == 1) p.feed.Hold(true);
        if (mode == 2) p.feed.SetWheel(true, 0);
        if (mode == 3) p.hands.pose.right.grip.tracked = false;
        if (mode == 4) p.hands.input.left.trigger = 1;
        if (mode == 5) right.squeeze = 1;
        if (mode == 6) p.hands.input.left.squeeze = 0;
        if (mode == 7) p.feed.SetCompassMark(nullptr);  // the scope or another overlay took the view
        right.trigger = 1;
        p.Send(walking);
        Check(attempts == before, "menus, lost hands and other actions never mark");
    }
    Player down(walking);
    down.hands.input.right.trigger = .8f;
    down.feed.SetCompassMark(Offer);
    Raise(down, walking);
    down.Step(walking, "0 0 0 0 0 0 204");
    Check(attempts == before, "a trigger already held cannot be taken by the compass");
}

void RemappedWalkingMark() {
    for (int profile : {0, 1}) {
        Player p(walking);
        Raise(p, walking);
        p.feed.SetCompassMark(Offer);
        p.Send(walking);
        core::ControlMap map{profile};
        std::swap(map.sources[7], map.sources[8]);
        std::swap(map.sources[3], map.sources[5]);
        p.hands.input.left.trigger = .9f;
        xr::BindControls(p.hands, map);
        p.Step(walking, "0 0 0 0 16384 0 0");
    }
}

void BothDisplays(const char* ride) {
    Player p(ride);
    auto& left = p.hands.input.left;
    left.trigger = .4f;
    p.hands.input.right.trigger = .8f;
    Raise(p, ride);
    Check(p.feed.ride_visor() == Full && p.feed.shows_interface(), "the default is the native interface for every ride");
    constexpr auto pedals = "0 0 0 0 0 102 204", tap = "0 0 0 0 16384 102 204";
    left.primary = true;
    p.Step(ride, pedals);  // no mark offered, no accidental dismount
    p.feed.SetRideVisor(true, true, true);
    p.Step(ride, pedals);  // the offer cannot take a button already down
    left.primary = false;
    p.Step(ride, pedals);
    left.primary = true;
    for (int i = 0; i < 25; ++i) p.Step(ride, i * 16 < 150 ? tap : pedals);
    left.squeeze = 0;
    p.Step(ride, pedals);
    Check(p.feed.ride_visor() == Hidden, "release hides the visor even while X stays down");
    left.primary = false;
    p.Step(ride, pedals);
    left.primary = true;
    p.Step(ride, tap);  // a new X outside the visor can get off
    left.primary = false;
    p.feed.SetRideVisor(false, false, false);
    left.squeeze = 1;
    for (int i = 0; i < 20; ++i) p.Send(ride);
    Check(p.feed.ride_visor() == Compact && p.feed.shows_interface(), "the compact bearing keeps the game's world markers");
    left.primary = true;
    for (int i = 0; i < 20; ++i) p.Step(ride, tap);  // compact preserves normal X holds
    p.feed.SetRideVisor(true, true, true);
    p.Step(ride, pedals);
    Check(p.feed.ride_visor() == Full, "switching to full immediately retires the bearing");
    left.primary = false;
    p.Step(ride, pedals);
    left.primary = true;
    p.Step(ride, tap);
    p.feed.SetRideVisor(true, true, false);
    p.Step(ride, pedals);  // the offer changed mid-press
    p.feed.SetRideVisor(true, true, true);
    p.Step(ride, pedals);
    p.hands.pose.left.grip.pose.position = {-.20f, 1.35f, -.40f};
    p.Step(ride, pedals);
    Check(p.feed.ride_visor() == Hidden, "lowering the hand ends the display and cannot leak held X");
}

void Interruptions() {
    Player p(motorcycle);
    auto& left = p.hands.input.left;
    p.feed.SetRideVisor(true, true, true);
    Raise(p, motorcycle);
    constexpr auto tap = "0 0 0 0 16384 0 0", up = "0 0 0 0";
    for (int i = 0; i < 12; ++i) {
        left.primary = i % 2 == 0;
        p.Step(motorcycle, i < 10 ? tap : up);
    }
    left.primary = true;
    p.Step(motorcycle, tap);
    p.hands.pose.left.grip.tracked = false;
    p.Step(motorcycle, up);
    Check(p.feed.ride_visor() == Hidden, "lost tracking closes the visor");
    p.hands.pose.left.grip.tracked = true;
    for (int i = 0; i < 20; ++i) p.Step(motorcycle, up);
    left.primary = false;
    left.squeeze = 0;
    p.Step(motorcycle, up);
    Raise(p, motorcycle);
    left.primary = true;
    p.Step(motorcycle, tap);
    p.feed.Hold(true);
    p.Step(motorcycle, up);
    p.feed.Hold(false);
    p.Step(motorcycle, up);
    for (const bool lost : {false, true}) {
        Player edge(coffin);
        Raise(edge, coffin);
        edge.hands.input.left.primary = true;
        if (lost) edge.hands.input.left.stick_inactive = true;
        else edge.hands.input.left.squeeze = 0;
        edge.Step(coffin, up);  // the tap came in the same sample as the end of the visor
        edge.Step(coffin, up);
    }
    Player swapped(coffin);
    swapped.hands.sticks_swapped = true;
    Raise(swapped, coffin);
    swapped.hands.pose.right.grip.tracked = false;
    swapped.Send(coffin);
    Check(swapped.feed.ride_visor() == Full, "losing the other stick's pose keeps the left visor open");
    swapped.hands.input.left.primary = true;
    swapped.Step(coffin, up);
    swapped.hands.pose.left.grip.tracked = false;
    swapped.Step(coffin, up);
    Check(swapped.feed.ride_visor() == Hidden, "the visor still needs the physical left hand");
    Player repeated(truck);
    repeated.feed.SetRideVisor(true, true, true);
    Raise(repeated, truck);
    auto& thumb = repeated.hands.input.left;
    thumb.primary = true;
    repeated.Step(truck, tap);
    thumb.primary = false;
    repeated.Step(truck, tap);
    thumb.primary = true;
    thumb.squeeze = 0;
    repeated.Step(truck, up);  // closing during a short pulse cannot turn a second tap into a long dismount
    repeated.Step(truck, up);
    thumb.primary = false;
    repeated.Step(truck, up);
    thumb.primary = true;
    repeated.Step(truck, tap);
}

void Changes() {
    Player p(truck);
    p.feed.SetRideVisor(false, true, false);
    Raise(p, truck);
    for (int i = 0; i < 25; ++i) p.Send(R"({"ok": true, "weapon": false})");
    Check(p.feed.ride_visor() == Compact, "a confirmed camera survives a delayed arms report");
    p.feed.SetRideVisor(false, false, false);
    p.Send(walking);
    Check(p.feed.shows_interface() && p.feed.ride_visor() == Hidden, "on foot the ear always has the native compass");
    p.hands.input.left.primary = true;
    p.Step(walking, "0 0 0 0 16384 0 0");
    p.hands.input.left.primary = false;
    p.feed.SetRideVisor(true, true, true);
    p.Send(truck);
    p.Send(truck);
    p.hands.input.left.primary = true;
    p.Step(walking, "0 0 0 0");  // the reply changed on the very sample of the tap
    p.feed.SetRideVisor(true, false, false);
    p.Step(walking, "0 0 0 0");

    Player cart(carrier);
    cart.feed.SetRideVisor(false, false, false);
    Raise(cart, carrier);
    Check(cart.feed.ride_visor() == Compact, "the floating carrier can also use the compact display");
    cart.feed.SetRideVisor(true, false, true);
    cart.Step(carrier, "0 0 0 0");
    Check(cart.feed.ride_visor() == Full, "the carrier keeps its walking controls with the full display");
    cart.hands.input.left.primary = true;
    cart.Step(carrier, "0 0 0 0 16384 0 0");
    cart.Step(walking, "0 0 0 0");
    Check(cart.feed.ride_visor() == Hidden, "a walk cannot inherit the carrier's marker press");
}

}  // namespace

int main() {
    WalkingMark();
    WalkingProtection();
    RemappedWalkingMark();
    RepeatedCompassTick();
    for (const auto ride : {coffin, motorcycle, truck, riding, unknown_ride}) BothDisplays(ride);
    Interruptions();
    Changes();
    return failures ? 1 : 0;
}
