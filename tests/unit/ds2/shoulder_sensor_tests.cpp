// The Odradek stays on the back while the headset shows the player's own eyes, on foot and on a ride, over stand-ins of the two
// functions of the game that place it: the one that hangs it from the camera (0xDDC440) and the one that turns it (0xDDB630).
#include "ds2/shoulder_sensor.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/shoulder_hold.h"
#include "decima/record.h"
#include "ds2/hand_cargo.h"

namespace {
using ds2::Drawn;
using ds2::OwnEyes;
using enum ds2::SensorView;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "shoulder sensor: %s\n", why.c_str());
    std::exit(1);
}

void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
std::uintptr_t At(const void* where) { return reinterpret_cast<std::uintptr_t>(where); }

alignas(16) std::array<std::uint8_t, 0x420> arm{};
void (*detour)(void*) = nullptr;
void (*turn_detour)(void*, float) = nullptr;

// The player, and the part of it that says what is drawn of the body: +0x5A0 hidden, +0x2140 only its shadow.
alignas(8) std::array<std::uint8_t, 0x5800> player{};
alignas(8) std::array<std::uint8_t, 0x2200> model{};
void Body(bool only_shadow) { Put(model, 0x2140, std::uint64_t{only_shadow ? 0x800u : 0u}); }

alignas(8) std::array<std::uint8_t, 0x140> entity{}, sensor{}, sensor_entity{};  // of the arm, whose parent is the player's
alignas(8) std::array<std::uint8_t, 0x280> mover{};  // hangs the arm from its joint, with an offset at +0x90

bool on_board = false;     // the camera set of the board, 183
bool only_shadow = false;  // what the game asks of the arm

// The rule of the game's function: first person, and not the truck, hangs the arm from the camera. On the board that also takes
// back the request to draw only its shadow, which the arm gets, as all the equipment, while the body is only a shadow.
void GamePlaces(void* object) {
    auto* bytes = static_cast<std::uint8_t*>(object);
    bytes[0x416] = bytes[0x417] && !bytes[0x413];
    if (bytes[0x416] && on_board) only_shadow = false;
}
bool AtCamera() {
    arm[0x417] = 1;  // as the game renews it
    std::uint64_t shadow = 0;
    std::memcpy(&shadow, model.data() + 0x2140, sizeof shadow);
    only_shadow = shadow != 0;
    detour(arm.data());
    Check(arm[0x417] == 1, "the game's own copy of the flag is as it was after every call");
    return arm[0x416] != 0;
}

// The rule of the game's other function, as far as the heading goes: with bit 5 of the state up, where the parent faces, turned
// by the arm's own rotation at +0x340. The arm is aligned (bit 6) once two frames ask for the very same.
float parent = 0, faces = 0;
void GameTurns(void* object, float) {
    auto* bytes = static_cast<std::uint8_t*>(object);
    Put(mover, 0x90, core::Vec3{});  // written anew every time
    std::array<float, 4> own{};
    std::memcpy(own.data(), bytes + 0x340, sizeof own);
    const float before = faces;
    bytes[0xC8] &= 0xBF;
    if (!(bytes[0xC8] & 0x20)) return;
    faces = parent + 2 * std::atan2(own[2], own[3]) * 57.29578f;
    if (faces == before) bytes[0xC8] |= 0x40;
}
float Faces() {
    const auto whole = arm;
    turn_detour(arm.data(), 0.011f);
    Check(std::memcmp(whole.data() + 0x340, arm.data() + 0x340, 16) == 0, "the arm's own rotation is as it was after every call");
    return faces;
}
void Facing(float want, const std::string& why) {
    const float is = Faces();
    Check(std::abs(std::remainder(is - want, 360.0f)) < 0.1f, why + ": " + std::to_string(is));
}

// The mod has drawn the trunk so many degrees to the left of where the game's body faces.
void Trunk(float left, std::uint64_t now) {
    ds2::HandsNow hands{};
    hands.player = At(player.data());
    hands.forward = {-std::sin(left / 57.29578f), std::cos(left / 57.29578f), 0};
    ds2::FeelShoulderSensor(now, hands);
}

void Hook() {
    static decima::Record record{};
    record.kind = 4;
    record.size = 0x420;
    alignas(8) static std::array<std::uint8_t, 8> method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
    const auto reach = static_cast<std::int32_t>(At(&record) - (At(method.data()) + 7));
    std::memcpy(method.data() + 3, &reach, sizeof reach);
    static std::uintptr_t table[2]{At(method.data()), 0};
    Put(arm, 0, At(table));

    static live::Host host{};
    static std::atomic<std::int32_t> inside = 0;
    host.inside = &inside;
    host.log = [](const char*) {};
    host.guard = [](void (*body)(void*), void* context) { body(context); return true; };
    host.find = [](const char* name, const char*) -> void* {
        return name == decima::kOdradekArmPlace.name ? reinterpret_cast<void*>(&GamePlaces) :
               name == decima::kOdradekArmTurn.name ? reinterpret_cast<void*>(&GameTurns) : nullptr;
    };
    host.hook = [](void* place, void* mine, void** original) {
        *original = place;
        if (place == reinterpret_cast<void*>(&GamePlaces)) detour = reinterpret_cast<void (*)(void*)>(mine);
        else turn_detour = reinterpret_cast<void (*)(void*, float)>(mine);
        return true;
    };
    static decima::Record hangs{};
    hangs.kind = 4;
    hangs.size = 0x280;
    alignas(8) static std::array<std::uint8_t, 8> its_method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
    const auto its_reach = static_cast<std::int32_t>(At(&hangs) - (At(its_method.data()) + 7));
    std::memcpy(its_method.data() + 3, &its_reach, sizeof its_reach);
    static std::uintptr_t its_table[2]{At(its_method.data()), 0};
    Put(mover, 0, At(its_table));
    for (std::size_t row = 0; row < 3; ++row) {
        const core::Vec3 axis{row == 0 ? 1.f : 0, row == 1 ? 1.f : 0, row == 2 ? 1.f : 0};
        Put(mover, 0x60 + 0x10 * row, axis);
        Put(entity, 0x100 + 0xC * row, axis);
        Put(sensor_entity, 0x100 + 0xC * row, axis);
    }
    Put(entity, 0xC0, mover.data());
    Put(sensor, 0x48, sensor_entity.data());
    Put(arm, 0xF8, sensor.data());
    ds2::StartShoulderSensor(host, {At(table), At(&record), At(&hangs)});
    Check(detour && turn_detour, "the place and the turn of the arm are hooked");

    Put(player, 0x5720, model.data());
    Put(model, 0, At(GetModuleHandleW(nullptr)) + 0x324B8D8);
    Put(model, 0x48, player.data());
    Put(arm, 0x34C, 1.0f);  // the arm's own rotation: none
    Put(arm, 0x48, entity.data());
    Put(entity, 0x80, player.data());
}

std::string Report() {
    char answer[1024] = "";
    Check(ds2::OdradekCommand("odradek", answer, sizeof answer), "the command is its own");
    return answer;
}

// The arm swings its sensor; the hold sees where it stood one update ago, as in the game.
void Holds() {
    using core::Vec3;
    const Vec3 scan{-.16f, -.22f, .2f}, ahead{.35f, .70f, .05f};  // from the shoulder: as in a scan, and as in his fight
    for (const float rate : {28.f, 45.f, 90.f}) {
        core::ShoulderHold hold;
        Vec3 shift{}, stood = scan;
        float seconds = 0;
        const auto step = [&](Vec3 swung) {
            const Vec3 last = stood - shift;  // where it would have been, had it not been moved
            stood = swung + shift;            // the shift of the last update carries this one
            shift = hold.Hold(last, 1 / rate);
            seconds += 1 / rate;
            return stood;
        };
        const Vec3 held = scan + Vec3{0, .20f, 0};
        for (seconds = 0; seconds < 2;) step(scan);
        Check(core::Length(step(scan) - held) < 1e-3f, "in a scan the arm comes 20 cm ahead of where the game has it");
        // A swing to the front within a third of a second, and there it stays.
        const auto out = [](Vec3 at) { return std::max(0.f, at.y - core::ShoulderHold::kAhead) + std::max(0.f, at.x - core::ShoulderHold::kMost.x); };
        float worst = 0;
        for (seconds = 0; seconds < .33f;) worst = std::max(worst, out(step(scan + (ahead - scan) * std::min(1.f, seconds / .33f))));
        for (seconds = 0; seconds < .30f;) step(ahead);
        for (seconds = 0; seconds < 2;) Check(out(step(ahead)) < .02f, "a sensor that the game holds ahead of him stands at his shoulder");
        Check(worst < .45f, "and is on its way there while it swings: " + std::to_string(worst));
        for (seconds = 0; seconds < 2;) step(scan);
        Check(core::Length(step(scan) - held) < .01f, "and is let go when the game takes it back");
    }
    core::ShoulderHold hold;
    hold.Hold({.5f, .8f, 0}, .1f);
    Check(core::Length(hold.shift()) > .5f && core::Length(hold.Hold({0, 9, 0}, .1f)) == 0, "an arm far away is not on this back");
    Check(core::Length(hold.Hold({std::nanf(""), 0, 0}, .1f)) == 0, "nor is one that is nowhere");
}

// How far the head turns left before the sensor enters the left field of view. Increase its forward offset with `more`.
float Glance(core::Vec3 end, float more = 0) {
    constexpr float kEyeAside = .032f, kEyeAhead = .107f, kShoulder = .18f, kHead = .095f, kField = 54;
    for (float turn = 0; turn < 90; turn += .5f) {
        const float c = std::cos(turn / 57.29578f), s = std::sin(turn / 57.29578f);
        const float left = kShoulder - end.x - kEyeAhead * s - kEyeAside * c, ahead = end.y + kHead + more - kEyeAhead * c + kEyeAside * s;
        if (std::atan2(left, ahead) * 57.29578f - turn <= kField) return turn;
    }
    return 90;
}

void InSight() {
    using core::ShoulderHold, core::Vec3;
    // At a turn of about 45 degrees the sensor should just reach the edge of the picture.
    const Vec3 seen{-.16f, -.08f, .33f};
    Check(std::abs(Glance(seen) - 45) < 3, "the sensor reaches the edge at the expected angle: " + std::to_string(Glance(seen)));
    for (const float out : {-.12f, -.16f, -.22f}) {
        const float turn = Glance(ShoulderHold::Held({out, seen.y, seen.z}));
        Check(turn > 18 && turn < 28, "a small turn of the head shows its head: " + std::to_string(turn));
        Check(Glance(ShoulderHold::Held({out, .7f, seen.z}), .05f) > 10, "and a look straight on does not, wherever the game swings it");
    }
    // Lowered it would come through the straps, the arm or the cargo.
    for (const Vec3 low : {Vec3{-.10f, -.32f, -.01f}, Vec3{-.12f, -.20f, .04f}, Vec3{-.30f, -.50f, -.30f}})
        Check(core::Length(ShoulderHold::Held(low) - low) < 1e-6f, "lowered behind the shoulder it stays where the game has it");
    Vec3 last = ShoulderHold::Held({-.16f, -.22f, -.1f});
    for (float z = -.1f; z < .5f; z += .01f) {
        const auto held = ShoulderHold::Held({-.16f, -.22f, z});
        Check(core::Length(held - last) < .03f, "and it comes ahead little by little as it rises");
        last = held;
    }
}

}  // namespace

int main() {
    Holds();
    InSight();
    char none[8] = "";
    Check(!ds2::OdradekCommand("scanner", none, sizeof none), "and no other is");
    Check(Report() == R"({"ok": false, "why": "no arm of the Odradek has been placed yet"})", "nothing to say yet: " + Report());

    Hook();
    const auto now = [] { return GetTickCount64(); };
    Check(AtCamera(), "without VR the game does as it always did");

    // Both eyes drawn for a second, and a player on foot.
    ds2::GameEyes().Drew(true, now() - 1000);
    ds2::GameEyes().Drew(true, now());
    ds2::NoteSensorView(OnFoot, player.data(), now());
    Check(!AtCamera(), "in the headset, on foot, the arm stays on the back");
    Check(Report().starts_with(R"({"ok": true, "at_camera": false, "first_person": true, "animation": 0, "view": "on foot", "body_drawn": true, "to_parent": false, "turned": false, "kept": 1, )"),
          "and the report says so: " + Report());
    arm[0x413] = 1;
    Check(!AtCamera(), "as it does where the game keeps it there itself");
    arm[0x413] = 0;

    ds2::NoteSensorView(Other, player.data(), now());
    Check(AtCamera(), "through another camera, as in a scene, it is the game's again, at once");
    ds2::NoteSensorView(OnFoot, player.data(), now());
    Check(!AtCamera(), "and back on foot it is on the back");

    ds2::GameEyes().Drew(false, now() - 100);
    ds2::NoteSensorView(OnFoot, player.data(), now());
    Check(AtCamera(), "a flat picture is the game's");
    ds2::GameEyes().Drew(true, now());
    ds2::NoteSensorView(OnFoot, player.data(), now());
    Check(!AtCamera(), "until the first pair is drawn again");

    // On a ride the arm stays on the back as long as the body it hangs from is drawn. The game draws only the shadow of a rider of
    // the board, and of the arm with it; the mod has the body drawn. An arm on the back of a mere shadow would be gone.
    on_board = true;
    ds2::NoteSensorView(Riding, player.data(), now());
    Check(!AtCamera() && !only_shadow, "on the board, with the body drawn, the arm stays on the back and is seen");
    Body(true);
    Check(AtCamera() && !only_shadow, "while the rider is only a shadow the arm hangs from the camera, where the game shows it");
    Body(false);
    Check(!AtCamera() && !only_shadow, "and it is on the back again with the body");
    Put(model, 0x48, model.data());
    Check(AtCamera(), "a body that is not this player's says nothing");
    Put(model, 0x48, player.data());
    ds2::NoteSensorView(Riding, nullptr, now());
    Check(AtCamera(), "nor does a rider nobody knows");
    on_board = false;
    ds2::NoteSensorView(Riding, player.data(), now());
    Check(!AtCamera(), "on the motorcycle, whose rider the game draws itself, the arm is on the back too");

    // Crouched, the arm turns to where its parent faces: the player's entity, which on foot turns with the head and not the trunk.
    ds2::NoteSensorView(OnFoot, player.data(), now());
    arm[0xC8] = 0x24;
    parent = 75;
    Trunk(-60, now());
    Facing(15, "a head 75 degrees to the left leaves the arm with the trunk");
    Check((Faces(), arm[0xC8]) == 0x64, "and the arm still says that it is aligned, which a scan waits for");
    for (const float shake : {-60.8f, -59.3f, -60.0f, -61.1f}) {
        Trunk(shake, now());
        Faces();
        Check(arm[0xC8] == 0x64, "also while the head shakes by a degree");
    }
    parent = 30;
    Trunk(-15, now());
    Facing(15, "as the head comes back the arm stays");
    Put(arm, 0x348, 0.70710678f);
    Put(arm, 0x34C, 0.70710678f);
    Facing(105, "a turn of the arm's own goes on top");
    Put(arm, 0x348, 0.0f);
    Put(arm, 0x34C, 1.0f);
    Put(entity, 0x80, model.data());
    Facing(30, "the arm of another parent is left to it");
    Put(entity, 0x80, player.data());
    Trunk(-15, now() - 1000);
    Facing(30, "a trunk that is not drawn any more turns nothing");
    ds2::HandsNow bent{};
    bent.player = At(player.data());
    bent.forward = {0.1f, 0.1f, -0.99f};
    ds2::FeelShoulderSensor(now(), bent);
    Facing(30, "nor does one that is bent flat over the ground");
    Trunk(-15, now());
    ds2::NoteSensorView(Other, player.data(), now());
    Facing(30, "through another camera the turn is the game's");
    ds2::NoteSensorView(OnFoot, player.data(), now());
    Facing(15, "and with the player's own eyes it is the trunk's again");

    // With his shoulders 8 cm lower in the menu the back that the arm hangs from is lower too, and his gestures stay where they were.
    ds2::HandsNow lower{};
    lower.player = At(player.data());
    lower.SetShoulder(0, {-.18f, 0, 1.25f}, .08f);
    Check(std::abs(lower.shoulders[0]->z - 1.33f) < 1e-5f && !lower.shoulders[1], "the gestures go by his own shoulder");
    ds2::FeelShoulderSensor(now(), lower);
    Check(Report().find(R"("shoulder_high": 1.25,)") != std::string::npos, "and the sensor by the one that is drawn: " + Report());
    Trunk(-15, now());

    // A look back on the rope, a landing and a climb leave only his hands. The game knows nothing of that.
    const auto down = [] {
        core::Vec3 place;
        std::memcpy(&place, mover.data() + 0x90, sizeof place);
        return place.z;
    };
    Faces();
    Check(down() == 0, "the arm is at its joint");
    ds2::HideShoulderSensor(now() + 5000);
    Faces();
    Check(down() < -50, "with only his hands to be seen the arm is far out of sight");
    Trunk(-15, now() - 1000);
    Faces();
    Check(down() < -50, "also where the mod does not pose the trunk");
    ds2::NoteSensorView(Other, player.data(), now());
    Faces();
    Check(down() == 0, "a scene has it in its place");
    ds2::NoteSensorView(OnFoot, player.data(), now());
    ds2::HideShoulderSensor(now());
    Trunk(-15, now());
    Faces();
    Check(down() == 0, "and it is back at once");
    arm[0xC8] = 0x04;
    faces = 0;
    Check(Faces() == 0 && arm[0xC8] == 0x04, "an arm that follows its joint is left to it");

    const auto whole = arm;
    Put(arm, 0, std::uintptr_t{0});
    Check(AtCamera(), "an object that is no arm is left as it is");
    arm = whole;
    Check(!AtCamera(), "the arm is still known by its type");
    arm[0xC8] = 0x24;
    ds2::StopShoulderSensor();
    Check(AtCamera(), "after the mod stops the place is the game's");
    Facing(30, "and so is the turn");

    // The clock: 30 to 120 frames a second, a long frame, a late pair, and no camera at all.
    for (const std::uint64_t step : {8u, 11u, 14u, 33u}) {
        OwnEyes eyes;
        Check(eyes.Seen(0) == Other && eyes.Seen(1000) == Other, "nobody is seen before the first camera");
        std::uint64_t at = 1000;
        for (int frame = 0; frame < 300; ++frame, at += step) {
            eyes.Note(OnFoot, Drawn::Pair, at);
            Check(eyes.Seen(at) != Other && eyes.Seen(at + step) != Other, "from one camera to the next it holds");
        }
        at -= step;
        Check(eyes.Seen(at - 1) != Other, "for a thread that read the clock just before");
        Check(eyes.Seen(at + 150) != Other && eyes.Seen(at + OwnEyes::kLastsMs) != Other, "a long frame is not the end");
        Check(eyes.Seen(at + OwnEyes::kLastsMs + 1) == Other, "a camera that does not come back is");
        eyes.Note(OnFoot, Drawn::Changing, at + 200);
        Check(eyes.Seen(at + 200) != Other, "nor is a pair that is late");
        eyes.Note(OnFoot, Drawn::Flat, at + 260);
        Check(eyes.Seen(at + 260) == Other, "a flat picture is");
        eyes.Note(OnFoot, Drawn::Pair, at + 300);
        eyes.Note(Other, Drawn::Pair, at + 308);
        Check(eyes.Seen(at + 308) == Other, "and so is another camera, in the same frame");
    }
    std::puts("shoulder sensor: all passed");
}
