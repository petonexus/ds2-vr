// Local memory with the pad record the native controller selects before a button press.
#include "decima/ride_offer.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using decima::RideAction;
using Block = std::vector<std::byte>;
using Address = std::uintptr_t;
constexpr std::size_t kOffer = 0x48870 + 168 * 0x4d0;
constexpr std::size_t kSelectedRide = 0x25140 + 168 * 0xD8;
constexpr decima::RideTables kTables{0xA010, 0xB020, 0xC030, 0xD040};

Address At(const Block& b) { return reinterpret_cast<Address>(b.data()); }

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride offer: %s\n", why);
    std::exit(1);
}

template <class T>
void Put(Block& b, std::size_t offset, T value) {
    Check(offset + sizeof(value) <= b.size(), "fixture write is in range");
    std::memcpy(b.data() + offset, &value, sizeof(value));
}

struct Fixture {
    Block player = Block(0x5700), pad = Block(0xB6C40), controller = Block(0xA530), plugin = Block(0x68), page = Block(8);
    Fixture() {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(controller, 0, kTables.controller);
        Put(controller, 0x7548, 1);
        Put(controller, 0x73A0, At(plugin));
        Put(controller, 0x94 + 9 * 0x30 + 5 * 4, 1u << 8);
        Put(pad, 0, kTables.pad);
        Put(pad, 0x25068, At(controller));
        Put(plugin, 0, kTables.plugin);
        Put(plugin, 0x28, At(controller));
        Put(plugin, 0x60, At(pad));
        Put(pad, kOffer + 1, std::uint8_t{9});
        Put(pad, kOffer + 4, 168);
        Put(pad, kOffer + 8, 5);
        Put(pad, kOffer + 0x17, std::uint8_t{1});
        Put(pad, kOffer + 0x4C, 123u);
        Put(pad, kOffer + 0x58, 0x3965574);
        Put(pad, kOffer + 0x60, 1);
        Put(pad, kOffer + 0xA8, At(plugin));
        Put(pad, kOffer + 0xB8, 1);
        Put(pad, kOffer + 0xC8, std::uint64_t{0xABC});
        std::memcpy(pad.data() + kSelectedRide, pad.data() + kOffer, 0x50);
    }
    decima::RideOffer Read() const { return decima::ReadRideOffer(At(player), kTables); }
    void Hidden() const {
        const auto r = Read();
        Check(r.action != RideAction::Truck && r.action != RideAction::Motorcycle && !r.ticket && !r.target,
              "an absent or inconsistent native action must not look available");
    }
};

struct Site : Fixture {
    Block location = Block(0x60), resource = Block(0xC0), ui = Block(0x30);
    const std::size_t offer, selected;
    Site(unsigned function = 191, unsigned label = 9, bool hold = true)
        : offer(0x48870 + function * 0x4d0), selected(0x25140 + function * 0xd8) {
        Put(pad, kOffer + 4, 0);
        Put(plugin, 0, kTables.location);
        Put(plugin, 0x30, At(player));
        Put(controller, 0x94 + 9 * 0x30 + (function / 32) * 4, 1u << (function % 32));
        Put(location, 0x40, At(resource));
        Put(resource, 0xB0, At(ui));
        Put(ui, 0x24, function);
        Put(ui, 0x28, unsigned(hold));
        Put(ui, 0x2C, std::uint8_t(label));
        Put(pad, 0xB6844 + 4 * label, 0x43);
        for (const auto where : {offer, selected}) {
            Put(pad, where + 1, std::uint8_t{9});
            Put(pad, where + 4, function);
            Put(pad, where + 8, 0x43);
            Put(pad, where + 0x10, std::uint8_t(hold));
            Put(pad, where + 0x17, std::uint8_t(!hold));
            Put(pad, where + 0x4C, 321u);
        }
        Put(pad, offer + 0x54, 0xB);
        Put(pad, offer + 0xA8, At(plugin));
        Put(pad, offer + 0xD8, At(location));
    }
};

void Locations() {
    using enum RideAction;
    Site access;
    Check(access.Read() == decima::RideOffer{Terminal, 321, At(access.location)}, "hold X at a selected terminal");
    Check(Site(192, 141, false).Read().action == TerminalTap, "native tap at a terminal");
    Check(Site(192, 8).Read().action == Construction, "structure hold");
    Check(Site(191, 8, false).Read().action == ConstructionTap, "structure tap");
    Site(191, 10).Hidden();
    // A truck door and a terminal can overlap. Never guess the destination of X.
    Fixture truck;
    Site overlap;
    std::memcpy(overlap.pad.data() + kOffer, truck.pad.data() + kOffer, 0xE0);
    Put(truck.plugin, 0x28, At(overlap.controller));
    Put(truck.plugin, 0x60, At(overlap.pad));
    Put(overlap.controller, 0x94 + 9 * 0x30 + 5 * 4, (1u << 31) | (1u << 8));
    overlap.Hidden();
    Put(overlap.pad, kSelectedRide + 0x4C, 122u);
    Check(overlap.Read().action == Terminal, "last truck ticket cannot displace the current terminal");
    Put(overlap.pad, kSelectedRide + 0x4C, 123u);
    Put(overlap.pad, kOffer + 1, std::uint8_t{8});
    Put(overlap.pad, kSelectedRide + 1, std::uint8_t{8});
    Check(overlap.Read().action == Terminal, "a vehicle from another input page is ineligible");
    Put(overlap.pad, kOffer + 1, std::uint8_t{9});
    Put(overlap.pad, kSelectedRide + 1, std::uint8_t{9});
    Put(overlap.pad, kOffer + 0x16, std::uint8_t{1});
    Check(overlap.Read().action == Terminal, "disabled vehicle entry does not hide an active terminal");
    Site(178, 9).Hidden();
    for (int bad = 0; bad < 23; ++bad) {
        Site site;
        switch (bad) {
        case 0: Put(site.pad, site.offer + 0x16, std::uint8_t{1}); break;
        case 1: Put(site.pad, site.offer + 0x17, std::uint8_t{1}); break;
        case 2: Put(site.pad, site.offer + 0xD8, Address{1}); break;
        case 3: Put(site.pad, site.offer + 1, std::uint8_t{0}); break;
        case 4: Put(site.pad, site.offer + 0x4C, 0); break;
        case 5: Put(site.pad, site.offer + 8, 0x44); break;
        case 6: Put(site.plugin, 0, kTables.plugin); break;
        case 7: Put(site.plugin, 0x30, At(access.player)); break;
        case 8: Put(site.ui, 0x24, 192); break;
        case 9: Put(site.ui, 0x28, 2); break;
        case 10: Put(site.ui, 0x2C, std::uint8_t{141}); break;
        case 11: Put(site.pad, 0x2510E, std::uint8_t{1}); break;
        case 12: Put(site.pad, site.selected + 0x4C, 123); break;
        case 13: Put(site.pad, site.selected + 0x16, std::uint8_t{1}); break;
        case 14: Put(site.pad, site.selected + 0x10, std::uint8_t{0}); break;
        case 15: Put(site.controller, 0x7548, 14); break;
        case 16: Put(site.controller, 0x94 + 9 * 0x30 + 5 * 4, 0); break;
        case 17: Put(site.plugin, 0x60, At(access.pad)); break;
        case 18: Put(site.plugin, 0x28, At(access.controller)); break;
        case 19: Put(site.location, 0x40, Address{0}); break;
        case 20: Put(site.resource, 0xB0, Address{0}); break;
        case 21: Put(site.pad, site.offer + 0x54, 0); break;
        case 22: Put(site.pad, site.selected + 8, 0x44); break;
        }
        site.Hidden();
    }
}

void LadderOffer() {
    constexpr unsigned function = 192;
    constexpr std::uint32_t ticket = 21;
    constexpr std::uint64_t handle = 0xABC;
    constexpr Address elude = 0xE050;
    constexpr std::size_t offer = 0x48870 + function * 0x4D0, selected = 0x25140 + function * 0xD8;
    Fixture f;
    Put(f.pad, kOffer + 4, 0u);
    Put(f.controller, 0x94 + 9 * 0x30 + (function / 32) * 4, 1u);
    Put(f.plugin, 0, elude);
    Put(f.plugin, 0x30, At(f.player));
    Put(f.pad, offer + 1, std::uint8_t{9});
    Put(f.pad, offer + 4, function);
    Put(f.pad, offer + 8, 74u);
    Put(f.pad, offer + 0x4C, ticket);
    Put(f.pad, offer + 0xA8, At(f.plugin));
    Put(f.pad, offer + 0xC8, handle);
    std::memcpy(f.pad.data() + selected, f.pad.data() + offer, 0x50);
    auto tables = kTables;
    tables.elude = elude;
    const auto read = [&] { return decima::ReadRideOffer(At(f.player), tables); };
    Check(read() == decima::RideOffer{RideAction::LadderTap, ticket, handle}, "a selected native ladder Action offers Tap X");
    Put(f.pad, selected + 0x4C, ticket + 1);
    Check(!read().ticket, "a ladder that lost native X selection stays quiet");
    Put(f.pad, selected + 0x4C, ticket);
    Put(f.pad, offer + 0x16, std::uint8_t{1});
    Check(!read().ticket, "a disabled ladder stays quiet");
    Put(f.pad, offer + 0x16, std::uint8_t{0});
    Put(f.pad, offer + 8, 29u);
    Put(f.pad, selected + 8, 29u);
    Check(!read().ticket, "another Action key cannot stand in for the ladder");
    Put(f.pad, offer + 8, 74u);
    Put(f.pad, selected + 8, 74u);
    Put(f.controller, 0x7548, 24);
    Check(!read().ticket, "the ladder entry hint ends as soon as the player is attached");
}

// The game offers to climb up something on foot, and its plugin holds the point of the edge.
struct Step : Fixture {
    static constexpr unsigned kFunction = 192;
    static constexpr Address kStepOn = 0xF060;
    static constexpr std::size_t kTap = 0x48870 + kFunction * 0x4D0, kTapSelected = 0x25140 + kFunction * 0xD8;
    Block climb = Block(0x340);
    decima::RideTables tables = kTables;
    Step() {
        tables.step_on = kStepOn;
        Put(pad, kOffer + 4, 0u);
        Put(controller, 0x94 + 9 * 0x30 + (kFunction / 32) * 4, 1u);
        Put(player, 0xE8, std::array{1520.0, -340.0, 25.0});
        Put(climb, 0, kStepOn);
        Put(climb, 0x28, At(controller));
        Put(climb, 0x30, At(player));
        Put(climb, 0x60, At(pad));
        Put(climb, 0x300, std::array{1520.25, -339.25, 26.5});
        Put(climb, 0x320, std::array{0.f, -.98f, .1f});
        Put(pad, kTap + 1, std::uint8_t{9});
        Put(pad, kTap + 4, kFunction);
        Put(pad, kTap + 8, 0x25u);
        Put(pad, kTap + 0x4C, 77u);
        Put(pad, kTap + 0xA8, At(climb));
        Select();
    }
    void Select() { std::memcpy(pad.data() + kTapSelected, pad.data() + kTap, 0x50); }
    auto Edge() const { return decima::ReadStepUp(At(player), tables); }
};

void EdgeToClimb() {
    const Step step;
    const auto edge = step.Edge();
    Check(edge && edge->edge == std::array{1520.25, -339.25, 26.5}, "the edge is where the game's plugin has it");
    Check(edge->out.x == 0 && std::abs(edge->out.y + 1) < 1e-5f && edge->out.z == 0, "and faces the player, level and one long");
    Check(!step.Read().ticket, "a climb is no ride");
    for (int bad = 0; bad < 15; ++bad) {
        Step other;
        switch (bad) {
        case 0: Put(other.pad, Step::kTap + 8, 74u), other.Select(); break;  // a ladder's key
        case 1: Put(other.climb, 0, Address{0xE050}); break;
        case 2: Put(other.climb, 0x30, At(other.page)); break;
        case 3: Put(other.climb, 0x60, At(other.page)); break;
        case 4: Put(other.controller, 0x7548, 22); break;  // he already climbs
        case 5: Put(other.pad, Step::kTapSelected + 0x4C, 78u); break;
        case 6: Put(other.pad, Step::kTap + 0x16, std::uint8_t{1}); break;
        case 7: Put(other.pad, 0x2510E, std::uint8_t{1}); break;
        case 8: Put(other.climb, 0x300, std::array{1530.0, -339.25, 26.5}); break;
        case 9: Put(other.climb, 0x300, std::array{1520.25, -339.25, 36.5}); break;
        case 10: Put(other.climb, 0x300, std::array{std::nan(""), -339.25, 26.5}); break;
        case 11: Put(other.climb, 0x320, std::array{0.f, 0.f, 1.f}); break;
        case 12: Put(other.climb, 0x320, std::array{std::nanf(""), -1.f, 0.f}); break;
        case 13: Put(other.controller, 0x94 + 9 * 0x30 + (Step::kFunction / 32) * 4, 0u); break;
        case 14: other.tables.step_on = 0; break;  // another build of the game
        }
        if (other.Edge()) std::fprintf(stderr, "case %d\n", bad);
        Check(!other.Edge(), "no edge from an offer that is not whole");
    }
}

// A weapon that bars the climb takes the offer away. The sensor behind it goes on seeing the edge.
void EdgeBehindAWeapon() {
    struct Barred : Step {
        Block list = Block(0x100), holder = Block(0x300), flags = Block(0x600), sensor = Block(0xA0);
        Barred() {
            Put(pad, kTap + 8, 0u), Select();
            Put(controller, 0x73A8, At(list));
            Put(list, 22 * 8, At(climb));
            Put(climb, 0x50, At(holder));
            Put(holder, 0x2A8, At(flags));
            Put(flags, 0x5D4, 1u << 14);
            Put(climb, 0x38, At(sensor));
            Put(sensor, 0x72, std::uint8_t{1});
            Put(sensor, 0x78, std::array{1520.25, -339.25, 26.5});
            Put(sensor, 0x90, std::array{0.f, -.98f, .1f});
        }
        auto Seen() const { return decima::ReadBarredStepUp(At(player), tables); }
    };
    const Barred step;
    Check(!step.Edge(), "no tap is offered");
    const auto edge = step.Seen();
    Check(edge && edge->edge == std::array{1520.25, -339.25, 26.5} && edge->out.y < -.999f && !edge->out.z, "and the edge is known all the same");
    for (int bad = 0; bad < 8; ++bad) {
        Barred other;
        switch (bad) {
        case 0: Put(other.flags, 0x5D4, ~(1u << 14)); break;  // the climb is off for another reason
        case 1: Put(other.sensor, 0x72, std::uint8_t{0}); break;
        case 2: Put(other.controller, 0x7548, 22); break;
        case 3: Put(other.climb, 0, Address{0xE050}); break;
        case 4: Put(other.climb, 0x30, At(other.page)); break;
        case 5: Put(other.sensor, 0x78, std::array{1530.0, -339.25, 26.5}); break;
        case 6: Put(other.sensor, 0x90, std::array{0.f, 0.f, 1.f}); break;
        case 7: other.tables.step_on = 0; break;
        }
        if (other.Seen()) std::fprintf(stderr, "case %d\n", bad);
        Check(!other.Seen(), "no edge from a sensor that is not whole");
    }
}

// What 0x10079D0 writes for the vehicle beside him, and the count that 0xEDFE10 keeps in the record that the pad chose.
void TakeApart() {
    constexpr unsigned function = 158;
    constexpr std::size_t offer = 0x48870 + function * 0x4D0, chosen = 0x25140 + function * 0xD8;
    const auto beside = [&](unsigned text) {
        Fixture f;
        Put(f.controller, 0x94 + 9 * 0x30 + 4 * 4, 1u << (function % 32));
        for (const auto at : {offer, chosen}) {
            Put(f.pad, at + 1, std::uint8_t{9});
            Put(f.pad, at + 4, function);
            Put(f.pad, at + 8, text);
            Put(f.pad, at + 0x10, std::uint8_t{1});
            Put(f.pad, at + 0x18, 3.f);
            Put(f.pad, at + 0x4C, 77u);
        }
        Put(f.pad, offer + 0xA8, At(f.plugin));
        return f;
    };
    const auto read = [](const Fixture& f) { return decima::ReadTakeApart(At(f.player), kTables); };
    Check(!read(Fixture{}), "nothing to take apart without its record");
    for (const unsigned text : {0xD4u, 0x15Bu}) {
        auto f = beside(text);
        auto now = read(f);
        Check(now && now->allowed && now->share == 0, "an empty vehicle beside him may go");
        Put(f.pad, chosen + 0xB0, .75f);
        now = read(f);
        Check(now && std::abs(now->share - .25f) < 1e-6f, "the game has counted a quarter of its three seconds");
        for (const auto at : {offer, chosen}) Put(f.pad, at + 0x16, std::uint8_t{1});
        now = read(f);
        Check(now && !now->allowed, "with cargo on it the line is there and the game refuses");
        const auto state = decima::ReadMechanicsOffers(At(f.player), kTables);
        Check(state && state->selected[6] && state->selected[6]->function == function && state->selected[6]->disabled,
              "and the list of offers names it for a trial");
    }
    for (int bad = 0; bad < 8; ++bad) {
        auto f = beside(0xD4);
        switch (bad) {
        case 0: Put(f.pad, chosen + 0x4C, 78u); break;
        case 1: Put(f.pad, offer + 8, 0xD5u); break;
        case 2: Put(f.plugin, 0, kTables.location); break;
        case 3: Put(f.pad, 0x2510E, std::uint8_t{1}); break;
        case 4: Put(f.controller, 0x94 + 9 * 0x30 + 4 * 4, 0u); break;
        case 5: Put(f.pad, offer + 0x18, 0.f); break;
        case 6: Put(f.pad, offer + 0x10, std::uint8_t{0}); break;
        case 7: Put(f.pad, chosen + 0xB0, NAN); break;
        }
        Check(!read(f), "a record that is not whole offers nothing");
    }
}

// The functions after the first seven: what the crystal gesture and the count of offers go by.
struct Inputs : Fixture {
    static constexpr std::size_t Offer(unsigned function) { return 0x48870 + function * 0x4D0; }
    static constexpr std::size_t Chosen(unsigned function) { return 0x25140 + function * 0xD8; }
    Inputs() { Put(pad, kOffer + 4, 0u); }  // no vehicle beside him
    void Publish(unsigned function, std::uint32_t ticket) {
        const std::size_t word = 0x94 + 9 * 0x30 + (function / 32) * 4;
        std::uint32_t mask = 0;
        std::memcpy(&mask, controller.data() + word, sizeof mask);
        Put(controller, word, mask | (1u << (function % 32)));
        Put(pad, Offer(function) + 1, std::uint8_t{9});
        Put(pad, Offer(function) + 4, function);
        Put(pad, Offer(function) + 8, 0x43u);
        Put(pad, Offer(function) + 0x17, std::uint8_t{1});
        Put(pad, Offer(function) + 0x4C, ticket);
        Put(pad, Offer(function) + 0xA8, At(plugin));
        Choose(function);
    }
    void Choose(unsigned function) { std::memcpy(pad.data() + Chosen(function), pad.data() + Offer(function), 0x50); }
    auto Offers() const { return decima::ReadMechanicsOffers(At(player), kTables); }
    bool Collects() const {
        const auto offers = Offers();
        return offers && decima::OnlyCollects(*offers);
    }
};

void EveryInput() {
    constexpr std::array<unsigned, 7> kFirst{168, 191, 192, 195, 242, 243, 158};
    for (std::size_t i = 0; i < kFirst.size(); ++i)
        Check(decima::kInputFunctions[i].function == kFirst[i], "the first seven keep their places, by which trials know them");
    const Inputs none;
    const auto empty = none.Offers();
    Check(empty && empty->whole, "a look at a pad that offers nothing is whole");
    for (std::size_t i = 0; i < decima::kInputFunctions.size(); ++i) {
        const auto function = decima::kInputFunctions[i].function;
        Check(empty && !empty->selected[i], "and names nothing");
        Inputs f;
        f.Publish(function, 40 + function);
        const auto offers = f.Offers();
        for (std::size_t j = 0; offers && j < offers->selected.size(); ++j)
            Check(offers->selected[j].has_value() == (i == j), "one offer is named in its own place alone");
        Check(offers && offers->whole && offers->selected[i]->function == function && offers->selected[i]->ticket == 40 + function &&
                  offers->selected[i]->key == 0x43 && offers->selected[i]->tap && !offers->selected[i]->hold && !offers->selected[i]->disabled,
              "with its ticket, its text and how the button is to be pressed");
        Check(f.Collects() == (function == 179), "and only collecting is something to collect");
    }
}

// Y also picks up cargo and the backpack, hands over and refills water. None of those may begin with a hand that sweeps by.
void Crystals() {
    for (const unsigned other : {162u, 203u}) {  // fire mode, building angle
        Inputs f;
        f.Publish(179, 9);
        f.Publish(other, 10);
        Check(!f.Collects(), "a tap that also changes the fire mode or the building angle cannot collect");
        Put(f.pad, Inputs::Chosen(other) + 0x4C, 11u);
        Check(f.Collects(), "an unselected competing action leaves Y free");
        const auto at = Inputs::Offer(other);
        Put(f.pad, at + 1, std::uint8_t{8});
        f.Choose(other);
        Check(f.Collects(), "a selection from another page leaves Y free");
        Put(f.pad, at + 1, std::uint8_t{9});
        Put(f.pad, at + 0x16, std::uint8_t{1});
        f.Choose(other);
        Check(f.Collects(), "a disabled change leaves Y free");
        Put(f.pad, at + 0x16, std::uint8_t{0});
        Put(f.pad, at + 0x10, std::uint8_t{1});
        Put(f.pad, at + 0x18, .5f);
        f.Choose(other);
        Check(!f.Collects(), "a long hold with a tap still competes for Y");
        Put(f.pad, at + 0x17, std::uint8_t{0});
        f.Choose(other);
        Check(f.Collects(), "a long hold alone cannot fire on a short Y");
        Put(f.pad, at + 0x18, .1f);
        f.Choose(other);
        Check(!f.Collects(), "a short hold can fire even without a tap");
        Put(f.controller, 0x94 + 9 * 0x30 + other / 32 * 4, other / 32 == 179 / 32 ? 1u << (179 % 32) : 0u);
        Check(f.Collects(), "an action missing from the current button mask leaves Y free");
    }
    for (const unsigned other : {178u, 180u, 181u, 331u, 247u, 192u}) {
        Inputs f;
        f.Publish(179, 9);
        Check(f.Collects(), "a crystal beside him can be collected");
        f.Publish(other, 10);
        Check(f.Collects() == (other == 192), "but not while the same button could do something else, and another button is no matter");
    }
    {
        Inputs f;
        f.Publish(179, 9);
        f.Publish(181, 10);
        Put(f.pad, Inputs::Offer(181) + 0xA8, Address{0});
        Check(!f.Collects(), "a selected handover with a missing owner still competes for Y");
        Put(f.pad, Inputs::Chosen(181) + 0x4C, 11u);
        Check(f.Collects(), "an unselected handover needs no owner");
    }
    for (int bad = 0; bad < 5; ++bad) {
        Inputs f;
        f.Publish(179, 9);
        switch (bad) {
        case 0: Put(f.pad, Inputs::Offer(179) + 0x16, std::uint8_t{1}), f.Choose(179); break;  // refused
        case 1: Put(f.pad, Inputs::Offer(179) + 0x10, std::uint8_t{1}), f.Choose(179); break;  // a hold
        case 2: Put(f.pad, Inputs::Chosen(179) + 0x4C, 8u); break;                             // the pad chose something else
        case 3: Put(f.controller, 0x7548, 14); break;                                          // he does not walk
        case 4: Put(f.pad, 0x2510E, std::uint8_t{1}); break;                                   // the pad is being written
        }
        Check(!f.Collects(), "without a whole offer there is nothing to collect");
    }
    decima::MechanicsOffers torn{{}, 1};
    torn.selected[7] = decima::SelectedInput{179, 0x43, 9, false, true, false, kTables.plugin};
    Check(decima::OnlyCollects(torn), "the same offer without the game");
    torn.whole = false;
    Check(!decima::OnlyCollects(torn), "an offer that changed under the look could be cargo");
}

// A piece on the ground beside the motorcycle or the board, with the place that the game keeps for it.
void PickupOnARide() {
    struct Riding : Inputs {
        Riding() {
            Publish(247, 9);
            Put(controller, 0x7548, 14);  // he rides
            Put(pad, Offer(247) + 0xF0, std::array{120.5f, -40.25f, 7.f});
            Put(pad, Offer(247) + 0x100, std::uint8_t{1});
        }
        auto Read() const { return decima::ReadRidePickup(At(player), kTables); }
    };
    Riding f;
    const auto piece = f.Read();
    Check(piece && piece->ticket == 9 && !piece->refused && piece->at.x == 120.5f && piece->at.y == -40.25f && piece->at.z == 7, "the piece and its place");
    const auto offers = f.Offers();
    Check(offers && decima::OnlyRidePickup(*offers, *piece), "the board's own pickup is the only short Y");
    {
        Riding overlap;
        overlap.Publish(178, 10);
        Block empty(8);
        for (const auto owner : {Address{0}, Address{1}, At(empty)}) {
            Put(overlap.pad, Inputs::Offer(178) + 0xA8, owner);
            const auto conflict = overlap.Offers();
            Check(!conflict || !decima::OnlyRidePickup(*conflict, *piece), "a selected pickup with an unknown owner still competes for Y");
        }
    }
    auto changed = *offers;
    changed.action = 1;
    Check(!decima::OnlyRidePickup(changed, *piece), "no old offer after dismounting");
    changed = *offers;
    changed.whole = false;
    Check(!decima::OnlyRidePickup(changed, *piece), "a torn selection cannot start a pickup");
    auto other_piece = *piece;
    ++other_piece.ticket;
    Check(!decima::OnlyRidePickup(*offers, other_piece), "the same button now offers a different piece");
    for (const unsigned other : {162u, 178u, 179u, 180u, 181u, 203u, 331u, 192u}) {
        Riding either;
        either.Publish(other, 10);
        const auto together = either.Offers();
        Check(together && decima::OnlyRidePickup(*together, *piece) == (other == 192), "other uses of Y take precedence, X does not");
    }
    Put(f.pad, Inputs::Offer(247) + 0x16, std::uint8_t{1});
    f.Choose(247);
    Check(f.Read() && f.Read()->refused, "one that nothing has room for is refused");
    Check(!decima::OnlyRidePickup(*offers, *f.Read()), "a crossed-out piece cannot be grabbed");
    for (int bad = 0; bad < 7; ++bad) {
        Riding other;
        switch (bad) {
        case 0: Put(other.pad, Inputs::Offer(247) + 0x100, std::uint8_t{0}); break;       // no place
        case 1: Put(other.pad, Inputs::Offer(247) + 0xF4, std::nanf("")); break;
        case 2: Put(other.pad, Inputs::Chosen(247) + 0x4C, 8u); break;                    // the button does something else
        case 3: Put(other.pad, Inputs::Offer(247) + 8, 0u), other.Choose(247); break;     // the game found no piece
        case 4: Put(other.pad, 0x2510E, std::uint8_t{1}); break;                          // the pad is being written
        case 5: Put(other.pad, 0x25068, At(f.controller)); break;                         // another player's pad
        case 6: Put(other.controller, 0x94 + 9 * 0x30 + 7 * 4, 0u); break;                // not on this page of the pad
        }
        Check(!other.Read(), "without a whole offer there is no piece");
    }
}

}  // namespace

int main() {
    EveryInput();
    Crystals();
    PickupOnARide();
    {
        Fixture fixture;
        constexpr unsigned function = 242;
        constexpr std::size_t offer = 0x48870 + function * 0x4D0, selected = 0x25140 + function * 0xD8;
        std::memcpy(fixture.pad.data() + offer, fixture.pad.data() + kOffer, 0xE0);
        Put(fixture.pad, offer + 4, function);
        auto state = decima::ReadMechanicsOffers(At(fixture.player), kTables);
        Check(state && !state->selected[4], "a saved carrier candidate on an inactive page is not a selected action");
        Put(fixture.controller, 0x94 + 9 * 0x30 + 7 * 4, 1u << (function % 32));
        state = decima::ReadMechanicsOffers(At(fixture.player), kTables);
        Check(state && !state->selected[4], "the carrier candidate that lost pad selection is withheld");
        std::memcpy(fixture.pad.data() + selected, fixture.pad.data() + offer, 0x50);
        state = decima::ReadMechanicsOffers(At(fixture.player), kTables);
        Check(state && state->selected[4] && state->selected[4]->function == function &&
              state->selected[4]->owner_table == kTables.plugin && state->selected[4]->tap,
              "the selected carrier action exposes the current function, owner type and gesture");
        Put(fixture.pad, 0x2510E, std::uint8_t{1});
        Check(!decima::ReadMechanicsOffers(At(fixture.player), kTables), "a pad update cannot report a stable offer");
    }
    TakeApart();
    Fixture stale;
    Put(stale.pad, kSelectedRide + 0x4C, 122u);
    stale.Hidden();
    Locations();
    LadderOffer();
    EdgeToClimb();
    EdgeBehindAWeapon();
    Fixture f;
    Check(f.Read() == decima::RideOffer{RideAction::Truck, 123, 0xABC}, "the selected truck entry owns this action");
    Put(f.pad, kOffer + 0x60, 2);
    Check(f.Read() == decima::RideOffer{RideAction::Motorcycle, 123, 0xABC}, "motorcycle entry is distinct");
    Put(f.pad, kOffer + 0x60, 3);
    Put(f.pad, kOffer + 8, 0x158);
    f.Hidden();
    Check(f.Read().action == RideAction::Unavailable, "a board candidate that lost native X selection cannot be used");
    std::memcpy(f.pad.data() + kSelectedRide, f.pad.data() + kOffer, 0x50);
    Check(f.Read() == decima::RideOffer{RideAction::Board, 123, 0xABC}, "the native selected board is distinct from a truck");
    for (const auto offset : {4, 8, 0x4C, 0x58, 0x60, 0xB8}) {
        Fixture missing;
        Put(missing.pad, kOffer + offset, 0);
        missing.Hidden();
    }
    Fixture disabled;
    Put(disabled.pad, kOffer + 0x60, 2);
    Put(disabled.pad, kOffer + 0x16, std::uint8_t{1});
    Put(disabled.pad, kOffer + 0x5C, 6u);
    disabled.Hidden();
    Check(disabled.Read().action == RideAction::Disabled, "the native disabled action is separate from no action");
    Check(disabled.Read().disabled_reason == 6u, "the disabled motorcycle keeps the game's reason");
    Check(!disabled.Read().cargo_denial, "a rejected offer that did not win the pad cannot show a cargo cue");
    std::memcpy(disabled.pad.data() + kSelectedRide, disabled.pad.data() + kOffer, 0x50);
    for (const auto reason : {2u, 5u, 6u}) {
        Put(disabled.pad, kOffer + 0x5C, reason);
        Check(disabled.Read().cargo_denial == decima::CargoFitDenial{At(disabled.plugin), 123, 0xABC},
              "a selected native cargo refusal identifies its own owner, ticket and vehicle");
        disabled.Hidden();
    }
    Put(disabled.pad, kOffer + 0x5C, 0u);
    Check(disabled.Read().disabled_reason == 0u && !disabled.Read().cargo_denial,
          "a native refusal for another reason cannot show a cargo cue");
    Put(disabled.pad, kOffer + 0x16, std::uint16_t{0});
    disabled.Hidden();
    Check(!disabled.Read().disabled_reason, "the gesture style alone does not give a reason");
    for (auto id : {std::uint64_t{0}, UINT64_MAX}) {
        Fixture absent;
        Put(absent.pad, kOffer + 0xC8, id);
        absent.Hidden();
    }
    for (int bad = 0; bad < 12; ++bad) {
        Fixture other;
        switch (bad) {
        case 0: Put(other.pad, kOffer + 0xA8, Address{1}); break;
        case 1: Put(other.plugin, 0, At(f.plugin)); break;
        case 2: Put(other.plugin, 0x60, At(f.pad)); break;
        case 3: Put(other.plugin, 0x28, At(f.controller)); break;
        case 4: Put(other.pad, 0, Address{0}); break;
        case 5: Put(other.controller, 0, Address{0}); break;
        case 6: Put(other.controller, 0x7548, 14); break;
        case 7: Put(other.pad, 0x25068, At(f.controller)); break;
        case 8: Put(other.controller, 0x73A0, Address{0}); break;
        case 9: Put(other.controller, 0x5B40, At(other.page)); break;
        case 10: Put(other.pad, 0x2510E, std::uint8_t{1}); break;
        case 11: Put(other.pad, kOffer + 0x60, 4); break;
        }
        other.Hidden();
    }
    Check(!decima::ResolveRideTables(), "a test executable must not identify as the game");
}
