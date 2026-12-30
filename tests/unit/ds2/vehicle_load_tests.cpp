// A made-up truck beside the player of cargo_game.h, through the real src/ds2/hand_cargo.cpp: a box that he holds at the bed goes onto
// it (issue 145), one of its boxes comes off through the list (issue 156), and a count that does not add up ends both.
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include "cargo_game.h"
#include "ds2/cargo_list.h"
#include "ds2/vehicle_beside.h"
#include "ds2/vehicle_list.h"

using namespace cargo_game;

namespace {

constexpr std::uint64_t kHeld = (1ull << 62) + 7, kOnTruck = kHeld + 1, kAlso = kHeld + 2;
constexpr float kFrame = 1000.f / 72;
// The truck stands at his left with its front ahead: the places of its bed go from 0.8 to 2.4 m out and from 1.2 m ahead to 0.8 behind.
constexpr Vec3 kTruckAt{-1.6f, 1.2f, 0};
constexpr Vec3 kFree{.3f, .3f, 1.2f}, kBed{-.60f, .30f, 1.3f}, kDoor{-.60f, 1.60f, 1.3f}, kElsewhere{.3f, .3f, 2};

struct Beside : Session {
    Block entity{0x14A0}, component{0x1B0}, load{0x60}, record{0xB0}, places{4 * 0x60};
    Model truck_model{entity.at()};
    Piece &held, &other, &also;

    explicit Beside(double mode, bool in_hand)
        : held(game.Add(kHeld, kNormal, kFree)), other(game.Add(kOnTruck, kNormal, {-1.6f, 0, 1})), also(game.Add(kAlso, kNormal, {-1.6f, .5f, 1})) {
        g_vehicle_mode = mode;
        game.Set(2, true);  // the player's own camera, in first person
        Field<Address>(entity.at()) = Table(0x33AF800);  // a truck
        Field<Address>(entity.at(), 0xC8) = truck_model.model.at();
        Field<Address>(entity.at(), 0x5F8) = component.at();
        Field<std::array<Vec3, 3>>(entity.at(), 0x100) = {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
        Drive(kTruckAt);
        Field<Address>(component.at()) = Table(0x327DB30);
        Field<Address>(component.at(), 0x48) = entity.at();
        Field<Address>(component.at(), 0x50) = load.at();
        Field<std::uint8_t>(load.at(), 0x10) = 6;
        Field<std::int32_t>(load.at(), 0x28) = 1;
        Field<Address>(load.at(), 0x30) = game.truck.at();
        Field<Address>(game.truck.at(), 0x08) = load.at();
        Field<std::int32_t>(game.truck.at(), 0xB0) = 4;
        Field<Address>(game.truck.at(), 0xB8) = places.at();
        truck_model.Put(1, {{}, {0, -1, .5f}});
        for (int i = 0; i < 4; ++i) {
            auto& place = Field<Link>(places.at(), i * 0x60 + 0x10);
            place = Link{{2, 0}};  // joint 1 of the model, in the middle of the bed
            place.offset[3] = {i & 1 ? .8f : -.8f, i & 2 ? 1.f : -1.f, .5f, 1};
        }
        Field<std::uint64_t>(record.at(), 0x8) = 0x7171;
        Field<Address>(record.at(), 0xA0) = entity.at();
        Field<Address>(game.pad.at(), 0x50) = Table(0x324AD70);
        Field<Address>(game.pad.at(), 0x60) = record.at();
        Field<std::uint32_t>(game.pad.at(), 0x1E0) = 1;
        for (auto* piece : {&other, &also}) Field<Address>(piece->info.at(), 0x98) = game.truck.at();
        game.LayOut();
        controllers[1].at = in_hand ? kFree : kElsewhere;
        Run(5);
        controllers[1].grip = in_hand ? 1.f : 0.f;
        Run(40);
        ds2::TakeCargoFeel();
    }
    void Drive(Vec3 to) { Field<std::array<double, 3>>(entity.at(), 0xE8) = {to.x, to.y, to.z}; }
    void Run(int frames) { for (int i = 0; i < frames; ++i) Frame(kFrame); }
    bool On(const Piece& piece) const { return piece.slot() == game.truck.at(); }
    bool InHand(const Piece& piece) const { return piece.slot() == game.hands[1].slot; }
    bool Has(std::string_view what) const { return ds2::HandCargoReport().find(what) != std::string::npos; }
    bool Logged(std::string_view what) const { return game.log.find(what) != std::string::npos; }
    // Whether a grip of the right hand here is kept from the vehicle.
    bool Near() const { return ds2::UpdateCargoSample(GetTickCount64(), {}).close[1]; }
    // The hand with the box comes there and opens.
    ds2::CargoFeel Bring(Vec3 to) {
        controllers[1].at = to;
        Run(40);
        const auto felt = ds2::TakeCargoFeel()[1];
        controllers[1].grip = 0;
        Run(20);
        return felt;
    }
};

void Loads() {
    g_case = "loads";
    Beside scene(2, true);
    Check(scene.InHand(scene.held) && scene.Has("\"kind\": \"truck\""), "he holds a box beside a truck: " + ds2::HandCargoReport());
    Check(scene.Bring(kBed) == ds2::CargoFeel::WouldStay, "the hand feels that the truck takes the box: " + ds2::HandCargoReport());
    Check(scene.On(scene.held) && scene.On(scene.other) && scene.On(scene.also), "opened there it is on the truck, with what was there");
    Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Stowed && scene.game.hands[1].put_downs == 0, "the hand feels it, and nothing went down");
    Check(scene.Logged("onto the vehicle, which has 2 -> 3"), "and the log counts: " + scene.game.log);
    Check(scene.Near(), "a grip here now is no wish to get in");
    scene.Run(60);
    Check(!ds2::RightHandAtVehicle(GetTickCount64()).rested, "nor does the hand that has just loaded a box ask for the list");
    scene.controllers[1].at = kElsewhere;
    scene.Run(40);
    Check(!scene.Near(), "away from the bed it is his again");
}

void BedBesideTheBackpack() {
    g_case = "at the bed behind the shoulder";
    Beside scene(2, true);
    scene.game.fits = [](std::uint8_t kind) { return kind != decima::kBackSlot; };
    scene.shoulders[1] = Vec3{.19f, 0, 1.50f};
    scene.controllers[1].at = {kBed.x, -.10f, kBed.z};
    scene.Run(30);
    Check(scene.Near() && ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "no signal from the truck while the full backpack has priority");
    Check(scene.Bring(kBed) == ds2::CargoFeel::WouldStay && scene.On(scene.held), "the bed can signal when it can take the case again");
}

void PutsDown() {
    const auto down = [](double mode, Vec3 to, bool room, const char* why) {
        Beside scene(mode, true);
        scene.game.fits = [room](std::uint8_t kind) { return kind || room; };
        scene.Run(20);
        const auto felt = scene.Bring(to);
        scene.Run(60);
        Check(!scene.held.slot() && felt == ds2::CargoFeel::None, std::string(why) + ": " + ds2::HandCargoReport());
        Check(scene.On(scene.other) && scene.On(scene.also) && !scene.Logged("onto the vehicle"), "and the truck keeps what it had");
        Check(mode >= 2 || !scene.Near(), "a hand is not kept from the truck while the switch is off");
    };
    g_case = "puts down";
    down(2, kFree, true, "away from the truck");
    down(2, kDoor, true, "at the door");
    down(2, kBed, false, "at a bed without room");
    down(1, kBed, true, "with a look only");
    down(0, kBed, true, "with the switch off");
}

void OnlyParked() {
    g_case = "only parked";
    Beside scene(2, true);
    Check(scene.Has("\"kind\": \"truck\""), "it stands");
    for (int i = 0; i < 40; ++i) scene.Drive(kTruckAt + Vec3{0, .01f * static_cast<float>(i), 0}), scene.Run(1);
    Check(scene.Has("\"beside\": null"), "a truck that rolls takes no box: " + ds2::HandCargoReport());
    scene.Run(40);
    Check(scene.Has("\"kind\": \"truck\""), "and again once it stands");
}

void TakesOff() {
    g_case = "takes off";
    Beside scene(2, false);
    scene.controllers[1].at = kDoor;
    scene.Run(60);
    Check(!scene.Near() && !ds2::RightHandAtVehicle(GetTickCount64()).at, "a hand at the door is not at the bed");
    scene.controllers[1].at = kElsewhere;
    scene.Run(20);
    scene.controllers[1].at = kBed;
    scene.Run(10);
    Check(ds2::RightHandAtVehicle(GetTickCount64()).at && !ds2::RightHandAtVehicle(GetTickCount64()).rested, "it has to rest there");
    scene.Run(40);
    Check(ds2::RightHandAtVehicle(GetTickCount64()).rested && scene.Near(), "then it asks for the list, and a grip gets him in nowhere");
    const auto open = [&](int frames) {
        for (int i = 0; i < frames; ++i) ds2::WantCargoList(GetTickCount64(), scene.game.player.at(), true), scene.Run(1);
    };
    open(4);
    const auto page = ds2::CargoListNow(GetTickCount64(), 0);
    Check(page && page->vehicle && page->total == 2, "the list has the load of the truck");
    const auto& row = page->rows[1];
    Check(row.fits && ds2::TakeFromCargoList(GetTickCount64(), row), "its second piece is asked for");
    auto &taken = row.id == kOnTruck ? scene.other : scene.also, &left = row.id == kOnTruck ? scene.also : scene.other;
    scene.controllers[1].grip = 1;
    scene.Run(40);
    Check(scene.InHand(taken) && scene.On(left), "it is in his right hand, and the other one is still on the truck: " + scene.game.log);
    Check(scene.Logged("off the vehicle, which has 2 -> 1"), "and the log counts: " + scene.game.log);
}

// The last one: it ends the moves of this program.
void StopsWhenTheCountIsWrong() {
    g_case = "the count is wrong";
    Beside scene(2, true);
    scene.game.lost = kOnTruck;
    scene.Bring(kBed);
    Check(scene.Logged("THE COUNT DOES NOT ADD UP") && scene.Has("\"off\": true") && !ds2::VehicleActs(), "it says so and stops: " + scene.game.log + ds2::HandCargoReport());
}

}  // namespace

int main() {
    Loads();
    BedBesideTheBackpack();
    PutsDown();
    OnlyParked();
    TakesOff();
    StopsWhenTheCountIsWrong();
    return 0;
}
