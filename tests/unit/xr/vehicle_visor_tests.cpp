// Physical X shares the dismount button. Only a fresh tap in the full visor may send a short marker press.
#include "vehicle_player.h"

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
    for (const auto ride : {coffin, motorcycle, truck, riding, unknown_ride}) BothDisplays(ride);
    Interruptions();
    Changes();
    return failures ? 1 : 0;
}
