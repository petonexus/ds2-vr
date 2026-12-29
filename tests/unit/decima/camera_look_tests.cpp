// The player's camera and the action flag in a stand-in for the game's memory.
#include "decima/camera_look.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numbers>

#include "core/pose.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "camera look: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x1000>;
using Controller = std::array<std::byte, 0x7400>;  // holds the tables of input functions, which reach 0x7318, and the stick
void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
template <class Value>
Value Get(const auto& bytes, std::size_t at) {
    Value value;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

constexpr std::uintptr_t kFirstPerson = 0x1234500;
constexpr std::uint32_t kVehicleBase = 0x2040BD48;

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }
float Apart(float a, float b) { return std::abs(std::remainder(a - b, 6.2831853f)) * 57.29578f; }
core::Quat Turned(float heading, float pitch) {
    return core::Multiply({0, 0, std::sin(heading / 2), std::cos(heading / 2)}, {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)});
}
// What the game's update makes of the angles in its memory: its base first, and the look on top (0xF1EF10).
core::Vec3 GameLooks(const auto& mode) {
    const auto look = Get<decima::CameraLook>(mode, 0xF90);
    return core::Rotate(core::Multiply(Get<core::Quat>(mode, 0x9F0), Turned(look.heading, look.pitch)), {0, 1, 0});
}

// S049: the walk after the ride went to 77 with the look at 152 (001), and to 8 with it at 83 (005).
void TheRideLeavesNoAngleUnderTheWalk(const Bytes& walking) {
    static std::array<std::byte, 0x3000> mode{};
    std::memcpy(mode.data(), walking.data(), walking.size());
    const auto goes = [&](float heading, float pitch) {
        decima::WriteLook(mode.data(), {Radians(pitch), Radians(heading)});
        return GameLooks(mode);
    };
    const auto off = [&](float heading, float pitch) {
        const auto ahead = goes(heading, pitch);
        return Apart(std::atan2(-ahead.x, ahead.y), Radians(heading)) + Apart(std::asin(ahead.z), Radians(pitch));
    };
    Put(mode, 0x9F0, Turned(Radians(-75), 0));
    Put(mode, 0xA10, 0u);
    Check(off(152, 0) > 74 && off(83, 0) > 74, "a base of another owner is left to the game, so this is the walk he had");
    Check(!decima::RideBaseHeading(mode.data()), "and the report has no ride under it");
    Put(mode, 0xA10, kVehicleBase);
    Check(Apart(*decima::RideBaseHeading(mode.data()), Radians(-75)) < .01f, "the report has the yaw the ride left");
    Put(mode, 0xA00, Turned(Radians(30), Radians(10)));
    Put(mode, 0x214B, std::uint8_t{1});
    Check(Apart(*decima::RideBaseHeading(mode.data()), Radians(30)) < .01f, "and on the board where the game says that it points");
    Put(mode, 0x214B, std::uint8_t{0});
    for (float heading : {152.f, 83.f, -10.f, -179.f})
        for (float pitch : {0.f, -40.f, 35.f, -79.f}) Check(off(heading, pitch) < .05f, "the first written look is where the game goes");
    const auto seen = decima::ReadLook((goes(152, -20), mode.data()), kFirstPerson);
    Check(seen && Apart(seen->heading, Radians(152)) < .05f && Apart(seen->pitch, Radians(-20)) < .05f, "and it reads back as it was meant");

    // The ride ended on a slope: its nose stays up under the walk, and the look is still the player's, on either side.
    for (float slope : {18.f, -18.f}) {
        Put(mode, 0x9F0, Turned(Radians(40), Radians(slope)));
        for (float heading = -180; heading < 180; heading += 15)
            for (float pitch : {0.f, -30.f, 30.f}) Check(off(heading, pitch) < .05f, "a slope under the base does not tilt or turn the look");
        // The head goes down to the feet and back. The body turns with the camera, so the direction cannot turn round.
        float before = Get<float>(mode, 0xF94);
        for (float pitch = 0; pitch > -80; pitch -= 1) {
            goes(40, pitch);
            const float now = Get<float>(mode, 0xF94);
            Check(pitch == 0 || Apart(now, before) < 6, "looking down at the feet does not turn the player round");
            before = now;
        }
        // The walk goes along the camera's forward, level (0xF66280), and the game holds the pitch of its angles at 80.
        for (float heading = -180; heading < 180; heading += 15) {
            for (float pitch : {-60.f, -70.f, -75.f, -80.f, -85.f, -90.f, 85.f}) {
                goes(heading, pitch);
                auto kept = Get<decima::CameraLook>(mode, 0xF90);
                kept.pitch = std::clamp(kept.pitch, Radians(-80), Radians(80));
                Put(mode, 0xF90, kept);
                const auto ahead = GameLooks(mode);
                Check(Apart(std::atan2(-ahead.x, ahead.y), Radians(heading)) < 1, "looking at the feet does not turn the walk aside on a slope");
            }
        }
    }

    const auto left_alone = [&](const char* why) {
        goes(152, -20);
        Check(Get<float>(mode, 0xF90) == Radians(-20) && Get<float>(mode, 0xF94) == Radians(152), why);
    };
    Put(mode, 0x9F0, core::Quat{.1f, .2f, .3f, .4f});
    left_alone("four numbers that are no turn are not a base");
    Put(mode, 0x9F0, core::Quat{0, std::sin(.2f), 0, std::cos(.2f)});
    left_alone("the game never gives a vehicle's base a roll, so that is something else");
    Put(mode, 0x9F0, core::Quat{0, 0, std::numeric_limits<float>::quiet_NaN(), 1});
    left_alone("nor is one with no number");
    Put(mode, 0x9F0, core::Quat{});
    goes(152, -20);
    Check(off(152, -20) < .05f, "a base that goes back to nothing turns nothing");
}

}  // namespace

int main() {
    {
        Bytes plugin{};
        const auto table = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x323E4D0;
        Put(plugin, 0, table);
        Put(plugin, 0x118, std::uint8_t{1});
        Put(plugin, 0x11A, std::uint8_t{2});
        const auto request = decima::FightingMove(plugin.data());
        Check(request == 2 && std::strcmp(decima::FightingMoveName(*request), "cargo") == 0,
              "the chosen cargo request is separate from the current combo");
        Put(plugin, 0, std::uintptr_t{0});
        Check(!decima::FightingMove(plugin.data()) && std::strcmp(decima::FightingMoveName(10), "combo") == 0,
              "an unrelated plugin cannot report a move and the glove combo stays a combo");
    }
    {
        constexpr std::uintptr_t game = 0x20000000, mod = 0x40000000;
        const auto automatic = reinterpret_cast<void*>(game + 0x1020D41);
        const auto explicit_rest = reinterpret_cast<void*>(game + 0x1020C12);
        const auto another_caller = reinterpret_cast<void*>(game + 0x110E876);
        const auto detour = reinterpret_cast<void*>(mod + 0xFEED);
        Check(decima::IsAutomaticRestCaller(game, std::array{detour, automatic}),
              "only the nearest native frame can show automatic rest");
        Check(!decima::IsAutomaticRestCaller(game, std::array{detour, explicit_rest}) &&
              !decima::IsAutomaticRestCaller(game, std::array{detour, another_caller, automatic}) &&
              !decima::IsAutomaticRestCaller(game, std::array{detour}), "leave every other caller's answer alone");
        const auto mount = reinterpret_cast<void*>(game + 0xF9AFD1);
        Check(decima::IsBoardMountCaller(game, std::array{detour, mount}) &&
              !decima::IsBoardMountCaller(game, std::array{detour, another_caller, mount}) &&
              !decima::IsBoardMountCaller(game, std::array{detour, automatic}) &&
              !decima::IsBoardMountCaller(game, std::array{detour}),
              "only the verified immediate board-mount caller can omit a camera clip");
        for (std::uint32_t clip : {0x36BBB2D8u, 0x0A9DCA90u, 0x5D599AE0u, 0x1AC30DFFu}) {
            Check(decima::BoardMountClip(clip, 3, 8, false), "each of the four native board mount clips is recognized");
            Check(!decima::BoardMountClip(clip, 1, 8, false) && !decima::BoardMountClip(clip, 3, 9, false) &&
                  !decima::BoardMountClip(clip, 3, 8, true), "a different action, mask or delay preserves the clip");
        }
        Check(!decima::BoardMountClip(0x36BBB2D9, 3, 8, false), "another clip stays native");
        const auto off_truck = reinterpret_cast<void*>(game + 0xF980BC), jumped = reinterpret_cast<void*>(game + 0xF96763);
        for (std::uint32_t clip : {0x7ED53E29u, 0x571091ABu, 0x42F34661u, 0x6B36E9E3u, 0x15371611u, 0x3271156Au, 0x0E576D22u, 0x59933D52u,
                                   0x5CB62224u, 0x683BE31Au, 0x25DFE2C4u}) {
            // He jumped off a truck under way at 32:40 of 24 December, and the first of the last three took both eyes for 5 s.
            const bool jump = clip == 0x5CB62224u || clip == 0x683BE31Au || clip == 0x25DFE2C4u;
            const auto own = jump ? jumped : off_truck, other = jump ? off_truck : jumped;
            Check(decima::TruckExitClip(clip, 0x18, false) && decima::JumpOffClip(clip) == jump,
                  "each of the cut-ins off a truck and a motorcycle is recognized, at a stop and under way");
            Check(!decima::TruckExitClip(clip, 8, false) && !decima::TruckExitClip(clip, 0x18, true),
                  "another mask or a delay preserves the clip");
            Check(decima::IsTruckExitCaller(game, std::array{detour, own}, clip) &&
                  !decima::IsTruckExitCaller(game, std::array{detour, other, own}, clip) &&
                  !decima::IsTruckExitCaller(game, std::array{detour, another_caller, own}, clip) &&
                  !decima::IsTruckExitCaller(game, std::array{detour, mount}, clip) && !decima::IsTruckExitCaller(game, std::array{detour}, clip),
                  "only the state that each belongs to can leave it out");
        }
        Check(!decima::TruckExitClip(0x5CB62225, 0x18, false), "another clip off a truck stays native");
        for (std::uint32_t clip : {0x53758BEDu, 0x01DB16B4u, 0x3DFD6EFCu, 0x6F53F3A5u, 0x75B4F600u, 0x3897A3D5u})
            Check(decima::BoardMountClip(clip, 1, 8, false) && !decima::BoardMountClip(clip, 3, 8, false) &&
                  !decima::BoardMountClip(clip, 2, 8, false), "each of the six cut-ins into a truck belongs to a truck");
        for (std::uint32_t clip : {0x11A19E23u, 0x4665CE53u, 0x7A43B61Bu, 0x5A9F4628u, 0x0D5B1658u, 0x317D6E10u})
            Check(decima::BoardMountClip(clip, 2, 8, false) && !decima::BoardMountClip(clip, 1, 8, false) &&
                  !decima::BoardMountClip(clip, 3, 8, false), "each of the six cut-ins onto a motorcycle belongs to a motorcycle");
        // His run S029 lost both eyes to the first two on a ladder and to the seventh at a heavy gun.
        const auto ladder = reinterpret_cast<void*>(game + 0x11000DE), heavy_gun = reinterpret_cast<void*>(game + 0x10F7952);
        for (std::uint32_t clip : {668614862u, 1369131063u, 0x0AFE889Eu, 0x52176EC1u, 0x24566638u, 0x7F33A691u, 1497016618u, 0x1E600AD0u}) {
            const bool gun = clip == 1497016618u || clip == 0x1E600AD0u;
            const auto own = gun ? heavy_gun : ladder, other = gun ? ladder : heavy_gun;
            const unsigned flags = gun ? 0u : 0x1000Cu;
            Check(decima::FootScene(clip, flags, nullptr, false) && !decima::FootScene(clip, flags ? 0u : 0x1000Cu, nullptr, false) &&
                  !decima::FootScene(clip, flags, nullptr, true) && !decima::FootScene(clip, flags, &game, false),
                  "the scenes of the ladder and of the heavy gun are known by their own masks, with no vehicle and no delay");
            Check(decima::IsFootSceneCaller(game, std::array{detour, own}, clip) &&
                  !decima::IsFootSceneCaller(game, std::array{detour, other, own}, clip) &&
                  !decima::IsFootSceneCaller(game, std::array{detour, mount}, clip) && !decima::IsFootSceneCaller(game, std::array{detour}, clip),
                  "and only the action that each belongs to can leave it out");
        }
        Check(!decima::FootScene(0x36BBB2D8, 8, nullptr, false) && !decima::FootScene(668614863u, 0x1000C, nullptr, false),
              "any other scene stays the game's");
        Bytes service{}, vehicle{};
        constexpr std::uint64_t target = 0x1000000100000067;
        Put(vehicle, 0x320, target);
        Check(decima::MatchBoardMountQueue(service.data(), vehicle.data(), target), "the full offered handle owns the clip");
        Check(!decima::MatchBoardMountQueue(service.data(), vehicle.data(), target - 1) &&
              !decima::MatchBoardMountQueue(service.data(), nullptr, target), "another board cannot inherit the offer");
        for (std::size_t bit = 0x1E; bit <= 0x23; ++bit) {
            Put(service, bit, std::uint8_t{1});
            // Headset, 24 December, 14:23:52: he got on the board while another camera had a turn, and saw the scene.
            Check(decima::MatchBoardMountQueue(service.data(), vehicle.data(), target) == (bit == 0x1F || bit == 0x20 || bit == 0x22),
                  "a scene that has yet to begin has priority, and neither the end of one nor another camera's turn has");
            Put(service, bit, std::uint8_t{0});
        }
        // Headset, 23 December, 09:51:34: the heavy gun came off the ground and the scene was not left out.
        for (std::size_t bit = 0x1E; bit <= 0x23; ++bit) {
            Put(service, bit, std::uint8_t{1});
            const auto marks = decima::CameraQueueMarks(service.data());
            Check(marks == std::uint64_t{1} << 8 * (bit - 0x1E), "each mark has its own byte");
            Check(decima::CameraSceneWaits(marks) == (bit == 0x1E || bit == 0x21 || bit == 0x23),
                  "the end of a scene that is over, and a turn that another camera has yet to take, keep no scene on foot in");
            Put(service, bit, std::uint8_t{0});
        }
        Check(!decima::CameraSceneWaits(decima::CameraQueueMarks(service.data())) && decima::CameraSceneWaits(decima::CameraQueueMarks(nullptr)),
              "an empty queue has none waiting, and one that cannot be read is not empty");
        constexpr std::uint64_t truck = 0x0E00000100000067, motorcycle = 0x0D00000100000067;
        Put(vehicle, 0x320, truck);
        Check(decima::MatchBoardMountQueue(service.data(), vehicle.data(), truck) &&
              !decima::MatchBoardMountQueue(service.data(), vehicle.data(), target), "a truck owns its own clip");
        Put(vehicle, 0x320, motorcycle);
        Check(decima::MatchBoardMountQueue(service.data(), vehicle.data(), motorcycle) &&
              !decima::MatchBoardMountQueue(service.data(), vehicle.data(), truck), "and so does a motorcycle");
        Put(vehicle, 0x320, std::uint64_t{0x0F00000100000067});
        Check(!decima::MatchBoardMountQueue(service.data(), vehicle.data(), 0x0F00000100000067), "a vehicle of another kind keeps the game's clips");
        std::array<std::byte, 0x5700> local{};
        std::array<std::byte, 0x7600> controls{};
        Bytes readiness{}, params{}, other{};
        Put(local, 0x5658, controls.data());
        Put(local, 0x56C8, params.data());
        Put(readiness, 0xA8, controls.data());
        Put(readiness, 0xB0, params.data());
        const auto owns = [&] { return decima::OwnAutomaticRest(readiness.data(), local.data()); };
        Put(controls, 0x7548, std::uint32_t{1});
        Check(owns(), "a readiness query belongs to the local player with ordinary on-foot control");
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Basic &&
              decima::CameraActionOf(nullptr) == decima::CameraAction::Other, "only known native action 1 is basic");
        Put(controls, 0x7548, std::uint32_t{8});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Rest, "take a break is native action 8");
        Put(controls, 0x7548, std::uint32_t{7});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Care, "the care of the pod is native action 7");
        Put(controls, 0x7548, std::uint32_t{13});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Jump, "a jump is native action 13");
        Put(controls, 0x7548, std::uint32_t{14});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Other, "a vehicle is not a foot posture");
        Put(controls, 0x7548, std::uint32_t{24});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Ladder, "a ladder is native action 24");
        for (const std::uint32_t action : {4, 18, 19, 25}) {
            Put(controls, 0x7548, action);
            Check(decima::CameraActionOf(local.data()) == decima::CameraAction::OnFeet, "a pickup, a blow, a parry, a hit");
        }
        Put(controls, 0x7548, std::uint32_t{22});
        Check(decima::CameraActionOf(local.data()) == decima::CameraAction::StepOn, "the way onto an edge is native action 22");
        for (const std::uint32_t action : {12, 21}) {
            Put(controls, 0x7548, action);
            Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Stumble, "a slip and a fall come over a walker");
        }
        for (const std::uint32_t action : {0, 9, 10, 11, 15, 34, 35, 36}) {
            Put(controls, 0x7548, action);
            Check(decima::CameraActionOf(local.data()) == decima::CameraAction::Other, "a rope, a scene and a room are none of these");
        }
        for (std::uint32_t action : {0, 8, 9, 13, 14}) {
            Put(controls, 0x7548, action);
            Check(!owns(), "rest, a different action and riding cannot count a headset turn here");
        }
        Put(controls, 0x7548, std::uint32_t{1});
        Put(readiness, 0xB0, other.data());
        Check(!owns(), "a different parameter owner cannot count a local headset turn");
        Put(readiness, 0xB0, params.data());
        Put(readiness, 0xA8, other.data());
        Check(!owns() && !decima::OwnAutomaticRest(readiness.data(), nullptr),
              "a different control path cannot count a local headset turn");
    }

    alignas(8) static Bytes mode{}, module{}, holder{}, player{}, action{}, part{}, collect{}, backpack{};
    alignas(8) static Bytes walking{}, fighting{}, asking{};
    alignas(8) static Controller controller{};
    Check(decima::FirstPersonModule(mode.data()) == 0, "another build has no known first-person module");
    Put(mode, 0x770, module.data());
    Put(mode, 0x780, std::uint16_t{177});
    Put(mode, 0xF90, decima::CameraLook{-0.2f, 1.5f});
    Put(module, 0, kFirstPerson);
    Put(module, 0x28, holder.data());
    Put(holder, 0x2A8, player.data());
    Put(player, 0x5D0, 0x1Cl);
    Put(action, 0x50, holder.data());
    Put(part, 0x48, holder.data());
    Put(collect, 0x18, player.data());
    Put(backpack, 0x90, holder.data());
    Put(fighting, 0x190, action.data());
    Put(asking, 0x150, action.data());
    Put(walking, 0x90, holder.data());
    Put(walking, 0xA0, controller.data());
    Put(walking, 0xA8, player.data());
    Put(action, 0x38, player.data());

    const auto look = decima::ReadLook(mode.data(), kFirstPerson);
    Check(look && look->pitch == -0.2f && look->heading == 1.5f, "read where the camera looks");
    decima::WriteLook(mode.data(), {0.1f, -2});
    Check(Get<float>(mode, 0xF90) == 0.1f && Get<float>(mode, 0xF94) == -2 && Get<float>(mode, 0xF98) == 0, "write both angles and nothing else");
    Check(!decima::ReadLook(mode.data(), 0) && !decima::ReadLook(mode.data(), kFirstPerson + 8) && !decima::ReadLook(nullptr, kFirstPerson),
          "another module is not first person");
    TheRideLeavesNoAngleUnderTheWalk(mode);
    Put(mode, 0x780, std::uint16_t{185});
    Check(!decima::ReadLook(mode.data(), kFirstPerson) && decima::ReadLook(mode.data(), kFirstPerson, true),
          "the pod's own first person is steered in the player's room, and nowhere else");
    Put(mode, 0x780, std::uint16_t{182});
    Check(!decima::ReadLook(mode.data(), kFirstPerson) && !decima::ReadLook(mode.data(), kFirstPerson, true), "nor is a vehicle on foot");

    alignas(8) static std::array<std::byte, 0x3000> whole{};
    std::memcpy(whole.data(), mode.data(), mode.size());
    const auto put = [&](std::size_t at, const auto& value) { std::memcpy(whole.data() + at, &value, sizeof value); };
    put(0x2E28, action.data());
    for (int kind = 0; kind < 13; ++kind) {
        Put(module, 0x10, static_cast<std::uint8_t>(kind));
        Check(decima::PlayersOwnView(whole.data()) == (kind == 6 || kind == 8 || kind == 9 || kind == 12), "only some modules are for playing");
        Check(decima::PlayersOwnView(whole.data(), true) == ((kind >= 6 && kind <= 9) || kind == 12), "and the room's own camera in the room");
    }
    Put(action, 0x440, action.data());
    Check(!decima::PlayersOwnView(whole.data()) && !decima::PlayersOwnView(nullptr), "the camera of a scene is not the player's");
    Check(!decima::PlayersOwnView(whole.data(), true), "in the room neither");
    Put(action, 0x440, nullptr);

    {   // out of his body: a camera of its own, with the look in the same place and no vehicle under it
        const auto table = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3244A88;
        const auto before = Get<std::uintptr_t>(module, 0);
        Check(!decima::ReadLookOutside(whole.data()) && !decima::ReadLookOutside(nullptr), "in his body he is not outside");
        Put(module, 0, table);
        put(0xF90, .25f), put(0xF94, -1.5f);
        const auto outside = decima::ReadLookOutside(whole.data());
        Check(outside && outside->pitch == .25f && outside->heading == -1.5f, "read where he looks out of his body");
        decima::WriteLookOutside(whole.data(), {-.5f, 2});
        Check(Get<float>(whole, 0xF90) == -.5f && Get<float>(whole, 0xF94) == 2 && Get<float>(whole, 0xF98) == 0, "and write it as it is");
        Check(!decima::ReadLook(whole.data(), kFirstPerson), "that is not first person");
        Put(action, 0x440, action.data());
        Check(!decima::ReadLookOutside(whole.data()), "a scene has its camera there too");
        Put(action, 0x440, nullptr);
        Put(module, 0, before);
    }

    Put(module, 0x18, player.data());
    Check(!decima::PlayerOf(mode.data()), "something else is not the player");
    Put(player, 0, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3233158);
    Check(decima::PlayerOf(mode.data()) == player.data() && !decima::PlayerOf(nullptr), "the camera leads to its player");

    auto* flags = decima::PlayerFlags(mode.data());
    Check(flags == reinterpret_cast<decima::ActionFlags*>(player.data() + 0x5D0) && decima::FlagsOfAction(action.data()) == flags,
          "the camera and an action lead to the same flags");
    Check(decima::FlagsOfPickup(part.data()) == flags && decima::FlagsOfCollect(collect.data()) == flags,
          "and so do the parts of a hand that pick up and collect");
    Check(decima::FlagsOfBackpackState(backpack.data()) == flags && decima::FlagsOfPickupButton(action.data()) == flags,
          "and a state that puts the backpack on again, and the Pickup button of the whole-body pick-up");
    Check(decima::FlagsOfFightingState(fighting.data()) == flags && decima::FlagsOfGunState(asking.data()) == flags,
          "and a state of a special move and one of a drawn gun, through their fighting plugin");
    Put(fighting, 0x190, nullptr);
    Put(asking, 0x150, nullptr);
    Check(!decima::FlagsOfFightingState(fighting.data()) && !decima::FlagsOfGunState(asking.data()) &&
              !decima::FlagsOfFightingState(nullptr) && !decima::FlagsOfGunState(nullptr),
          "without a fighting plugin there are no flags");
    Put(fighting, 0x190, action.data());
    Put(asking, 0x150, action.data());
    {
        alignas(8) static std::array<std::byte, 0x5700> entity{};
        alignas(8) static std::array<std::byte, 0x7600> driver{};
        Bytes riding{};
        Put(entity, 0x5658, driver.data());
        Put(entity, 0x56C8, player.data());
        Put(riding, 0x90, holder.data());
        Put(riding, 0xA0, driver.data());
        Put(driver, 0x7548, 14);
        const auto exit = [&] { return decima::VehicleExitFlags(riding.data(), entity.data()); };
        Put(player, 0x5D0, 0x80000004u);
        Check(!exit(), "a vehicle without a dismount command keeps its camera");
        Put(driver, 0x288, 0x2300u);
        Check(exit() == flags, "a driver's own X press lets the game evaluate the exit in VR");
        Put(driver, 0x288, 0u);
        Put(driver, 0x2E8, 0x100u);
        Check(exit() == flags, "release edge of the same action");
        Put(driver, 0x730C, 0x100u);
        Check(!exit(), "the game's action lock wins");
        Put(driver, 0x730C, 0u);
        Put(driver, 0x7548, 1);
        Check(!exit(), "no driver on foot");
        using decima::BoardView;
        const auto board = [&] { return decima::BoardViewOf(mode.data(), kFirstPerson, entity.data()); };
        Put(module, 0x18, entity.data());
        Put(mode, 0x780, std::uint16_t{183});
        Check(board() == BoardView::Other, "the driving bit still owns the board camera at the start of a transition");
        Put(player, 0x5D0, 0x204A4286u);
        Check(board() == BoardView::OnFoot, "the board camera can survive the end of the action and must be released");
        Check(decima::BoardViewOf(mode.data(), 0, entity.data()) == BoardView::Other &&
                  decima::BoardViewOf(mode.data(), kFirstPerson, nullptr) == BoardView::Other &&
                  decima::BoardViewOf(mode.data(), kFirstPerson + 8, entity.data()) == BoardView::Other,
              "only a known first-person module for the local player");
        Put(driver, 0x7548, 14);
        Check(board() == BoardView::Other, "an exit animation is neither a live ride nor a walk");
        Put(player, 0x5D0, 0x800838c4u);
        Check(board() == BoardView::Riding, "action 14 with the driving bit and the local board camera");
        put(0x780, std::uint16_t{183});
        put(0x79C, std::uint16_t{299});
        Put(entity, 0, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3233158);
        Put(module, 8, whole.data());
        Put(module, 0x10, std::uint8_t{6});
        Put(module, 0x20, driver.data());
        Put(module, 0x8C, std::uint8_t{0x10});
        put(0x38, entity.data());
        Put(player, 0xC68, std::uint64_t{0x1000000000000001});
        const auto entry = [&] { return decima::ReadBoardEntryView(whole.data(), kFirstPerson, entity.data()); };
        const auto entry_subject = entry();
        Check(entry_subject && entry_subject->set == 183 && entry_subject->classification == 0x10 &&
              entry_subject->vehicle_type == 0x10 && entry_subject->own && entry_subject->module_player,
              "the camera trace correlates the subjective module and the same player's vehicle reference");
        Put(module, 0, kFirstPerson + 8);
        Put(module, 0x10, std::uint8_t{4});
        Put(module, 0x18, player.data());
        put(0x79C, std::uint16_t{85});
        const auto entry_alternate = entry();
        Check(entry_alternate && entry_alternate->action == 14 && entry_alternate->request == 85 &&
              !entry_alternate->own && !entry_alternate->module_player && !entry_alternate->classification,
              "the same mode can record a native alternate view without reading a subjective class from it");
        put(0x38, player.data());
        Check(!entry(), "another mode's player cannot inherit the board entry trace");
        put(0x38, entity.data());
        put(0x79C, std::uint16_t{299});
        Put(module, 0, kFirstPerson);
        Put(module, 0x10, std::uint8_t{6});
        Put(module, 0x18, entity.data());
        Put(player, 0xC68, UINT64_MAX);
        const auto select = [&] { return decima::ReadBoardSelection(whole.data(), kFirstPerson); };
        const auto ridden = select();
        Check(ridden && !ridden->CanRefresh(), "an active driver cannot refresh the board class");
        Put(driver, 0x7548, 1);
        Put(player, 0x5D0, 4u);
        const auto walking_selection = select();
        Check(walking_selection && walking_selection->SameOwner(*ridden) && walking_selection->CanRefresh(),
              "only an empty post-exit vehicle reference refreshes a stale board class");
        put(0x79C, std::uint16_t{188});
        Check(select() && !select()->CanRefresh(), "a native subjective camera request wins");
        put(0x79C, std::uint16_t{299});
        put(0x7E6, std::uint8_t{1});
        Check(select() && !select()->CanRefresh(), "the native priority bit wins even before a request");
        put(0x7E6, std::uint8_t{0});
        put(0x778, module.data());
        Check(select() && !select()->CanRefresh(), "a pending camera module vetoes the refresh");
        put(0x778, nullptr);
        Put(player, 0xC68, std::uint64_t{0x1000000000000001});
        Check(select() && !select()->CanRefresh(), "a remaining vehicle reference vetoes the refresh");
        Put(player, 0xC68, UINT64_MAX);
        // After the selector returns the walking set, the caller still holds the old set until it resumes.
        const decima::CameraLook wanted{.1f, 1.45f};
        put(0xF90, decima::CameraLook{-.1f, .14f});
        Check(!decima::ReadLook(whole.data(), kFirstPerson), "ordinary steering has no view on the selection frame");
        Check(!decima::WriteBoardExitLook(whole.data(), kFirstPerson, *walking_selection, 183, wanted),
              "a native selection that keeps the rider camera does not inherit the walking view");
        put(0x778, module.data());
        Check(!decima::WriteBoardExitLook(whole.data(), kFirstPerson, *walking_selection, 177, wanted),
              "a transition to another camera takes priority over the pending walking look");
        put(0x778, nullptr);
        Check(decima::WriteBoardExitLook(whole.data(), kFirstPerson, *walking_selection, 177, wanted),
              "give the first walking camera the tracked heading before the native update resumes");
        put(0x780, std::uint16_t{177});
        Check(decima::ReadLook(whole.data(), kFirstPerson)->heading == wanted.heading,
              "the native walking set inherits the selected look");
        put(0x780, std::uint16_t{183});
        const auto change = [&](bool restore) {
            return decima::ChangeBoardClassification(whole.data(), kFirstPerson, *walking_selection, restore);
        };
        Check(change(false) && select()->classification == 0xFF && select()->set == 183,
              "the trial only changes the saved classification and leaves the camera set to native code");
        Check(change(true) && select()->classification == 0x10, "put back the saved classification after the native read");
        Check(change(false), "begin another selector read");
        Put(module, 0x8C, std::uint8_t{0x0D});
        Check(!change(true) && select()->classification == 0x0D, "leave a newer native classification in place");
        Put(module, 0x8C, std::uint8_t{0x10});
        put(0x7E6, std::uint8_t{1});
        Check(!change(false), "recheck priority before exchanging the byte");
        put(0x7E6, std::uint8_t{0});
        Put(module, 0x18, player.data());
        Check(!change(false) && Get<std::uint8_t>(module, 0x8C) == 0x10, "a new player cannot inherit the update");
        Put(module, 0x18, entity.data());
        put(0x780, std::uint16_t{177});
        Check(select() && select()->Applied() && !select()->CanRefresh(), "only a native foot set confirms the application");
        Check(change(false) && select()->classification == 0xFF && select()->set == 177,
              "commit only the classification when the update already chose a valid walking set");
        Put(module, 0x8C, std::uint8_t{0x10});
        Put(module, 0x8C, std::uint8_t{0xFF});
        Check(select()->CanStartMount(), "the known foot view can start this board offer");
        constexpr std::uint64_t mount_target = 0x1000000000000001;
        Put(player, 0xC68, mount_target);
        Check(!select()->CanStartMount() && !select()->BoundMount(mount_target), "a vehicle binding on foot is ambiguous");
        Put(driver, 0x7548, 14u);
        Check(select()->BoundMount(mount_target) && !select()->CanRefreshMount(mount_target),
              "a board bound before driving can skip the clip but may not select the rider camera");
        Put(player, 0x5D0, 0x80000004u);
        const auto mount = select();
        Check(mount->CanRefreshMount(mount_target) && !mount->CanRefreshMount(mount_target + 1),
              "only driving in the exact offered board can refresh the rider class");
        const auto mount_change = [&](bool restore) {
            return decima::ChangeMountClassification(whole.data(), kFirstPerson, *mount, mount_target, restore);
        };
        put(0x7E6, std::uint8_t{1});
        Check(!mount_change(false), "a newer native priority vetoes the mount selection");
        put(0x7E6, std::uint8_t{0});
        Put(player, 0xC68, mount_target + 1);
        Check(!mount_change(false), "a newer board binding vetoes the mount selection");
        Put(player, 0xC68, mount_target);
        Check(mount_change(false) && select()->classification == 0x10 && select()->set == 177,
              "only the selector class changes while the game owns the camera set");
        Check(mount_change(true) && select()->classification == 0xFF,
              "restore the previous class if the game did not apply the rider set");
        Check(mount_change(false), "prepare a second rider selection");
        Put(module, 0x8C, std::uint8_t{0x0E});
        Check(!mount_change(true) && select()->classification == 0x0E, "a newer native class wins over rollback");
        Put(module, 0x8C, std::uint8_t{0xFF});
        put(0x780, std::uint16_t{183});
        Check(select()->MountApplied(mount_target) && mount_change(false) && select()->classification == 0x10,
              "a native rider view confirms the classification for later exits");
        Put(driver, 0x7548, 1u);
        Put(player, 0x5D0, 4u);
        Put(player, 0xC68, UINT64_MAX);
        put(0x780, std::uint16_t{192});
        Check(select() && !select()->Applied() && !select()->CanRefresh(), "a different subjective view is not walking");
        Check(!change(false) && select()->classification == 0x10, "an unverified walking set cannot commit");
        Put(module, 0x20, controller.data());
        Check(!select(), "a camera using another controller is refused");
        Put(module, 0x20, driver.data());
        // The way out of a truck is the board's, with the truck's own kind (14) and camera set (182).
        constexpr std::uint64_t cab = 0x0E00000000000001;
        put(0x780, std::uint16_t{182});
        Put(module, 0x8C, std::uint8_t{0x0E});
        Put(driver, 0x7548, 14u);
        Put(player, 0x5D0, 0x80000004u);
        Put(player, 0xC68, cab);
        Check(select()->Seated() && !select()->CanRefresh(), "the driver of a truck sits in its own set");
        Put(driver, 0x7548, 1u);
        Put(player, 0x5D0, 4u);
        Check(!select()->CanRefresh(), "the truck is still bound");
        Put(player, 0xC68, UINT64_MAX);
        const auto left = select();
        Check(left->CanRefresh(), "out of the truck, its class is what holds the driver's camera");
        Check(decima::BoardViewOf(whole.data(), kFirstPerson, entity.data()) == BoardView::OnFoot,
              "a truck's camera that outlives the ride must be released");
        const auto leave = [&](bool restore) {
            return decima::ChangeBoardClassification(whole.data(), kFirstPerson, *left, restore);
        };
        Check(leave(false) && select()->classification == 0xFF && select()->set == 182 && leave(true) &&
              select()->classification == 0x0E, "the truck's own class comes back after the native read");
        Put(module, 0x8C, std::uint8_t{0x10});
        Check(!select()->Seated() && !leave(false) && select()->classification == 0x10, "the board's class is not the truck's");
        Put(module, 0x8C, std::uint8_t{0x0D});
        put(0x780, std::uint16_t{181});
        Check(select()->Seated() && select()->CanRefresh() &&
              decima::BoardViewOf(whole.data(), kFirstPerson, entity.data()) == BoardView::OnFoot, "a motorcycle is left the same way");
        put(0x780, std::uint16_t{182});
        Check(!select()->Seated() && !select()->CanRefresh(), "but not in a truck's set");
        Put(module, 0x8C, std::uint8_t{0xFF});
        put(0x780, std::uint16_t{177});
        Put(driver, 0x7548, 14u);
        Put(player, 0x5D0, 0x80000004u);
        Put(player, 0xC68, cab);
        const auto climbing = select();
        const auto climb = [&](bool restore) {
            return decima::ChangeMountClassification(whole.data(), kFirstPerson, *climbing, cab, restore);
        };
        Check(climbing->CanRefreshMount(cab) && climb(false) && select()->classification == 0x0E && climb(true) &&
              select()->classification == 0xFF, "a truck is entered under its own class");
        put(0x780, std::uint16_t{183});
        Check(!select()->MountApplied(cab), "the board's set is not a truck's");
        put(0x780, std::uint16_t{182});
        Check(select()->MountApplied(cab) && climb(false) && select()->classification == 0x0E, "the driver's view confirms it");
        Put(player, 0x5D0, 0x800838c4u);
        Put(driver, 0x7548, 14);
        const auto wheeled = [&] { return decima::WheeledViewOf(mode.data(), kFirstPerson, entity.data()); };
        Check(!wheeled(), "the coffin camera is not a wheeled vehicle");
        for (std::uint16_t set : std::array<std::uint16_t, 3>{181, 182, 187}) {
            Put(mode, 0x780, set);
            Check(wheeled() == set, "report the actual wheeled view without selecting a camera");
            Put(driver, 0x7548, 1);
            Check(!wheeled(), "a lingering camera is not a ride");
            Put(driver, 0x7548, 14);
            Put(module, 0x18, player.data());
            Check(!wheeled(), "reject another player's wheeled camera");
            Put(module, 0x18, entity.data());
        }
        Put(mode, 0x780, std::uint16_t{183});
        Put(module, 0x18, player.data());
        Check(board() == BoardView::Other, "another owner cannot select the board");
        Put(module, 0x18, entity.data());
        for (const auto set : {181, 182, 187, 192}) {
            Put(mode, 0x780, static_cast<std::uint16_t>(set));
            Check(board() == BoardView::Other, "motorbike, truck and hiding cameras must keep their own controls");
        }
        Put(player, 0x5D0, 0x204A4286u);
        Put(driver, 0x7548, 1);
        Put(mode, 0x780, std::uint16_t{177});
        Check(board() == BoardView::Other, "the on-foot camera must stay up");
        Put(player, 0x5D0, 0x80000004u);
        Put(driver, 0x7548, 14);
        Put(riding, 0xA0, controller.data());
        Check(!exit(), "another player's controller cannot borrow this player's flags");
        Put(riding, 0xA0, driver.data());
        Put(entity, 0x56C8, mode.data());
        Check(!exit() && !decima::VehicleExitFlags(nullptr, nullptr), "mismatched or missing parameters do nothing");
        Put(player, 0x5D0, 0x1Cl);
    }
    // The move level is in the parameters, 3 for the sprint. The sprint's control held (function 228: bit 4 of dword 7 of the
    // controller's held table at +0x274) is not enough: the game may refuse it, and then says nothing at the level.
    Check(!decima::FlagsOfSprintingState(walking.data()) && !decima::FlagsOfSprintingState(nullptr), "walking is not sprinting");
    Put(controller, 0x290, std::uint32_t{0x10});
    Put(controller, 0x3188, 1.0f);
    Check(!decima::FlagsOfSprintingState(walking.data()), "the control held with the stick pushed is not the sprint until the game says so");
    Put(controller, 0x290, std::uint32_t{0});
    Put(controller, 0x3188, 0.0f);
    Put(player, 0x34C, std::int32_t{3});
    Check(decima::FlagsOfSprintingState(walking.data()) == flags, "the game's own sprint lowers it, with or without the control");
    Put(player, 0x34C, std::int32_t{2});
    Check(!decima::FlagsOfSprintingState(walking.data()), "running is not sprinting");
    Put(player, 0x34C, std::int32_t{3});
    Put(walking, 0xA0, nullptr);
    Check(decima::FlagsOfSprintingState(walking.data()) == flags, "the level alone does not need the controller");
    Put(walking, 0xA8, nullptr);
    Check(!decima::FlagsOfSprintingState(walking.data()), "a state without its parameters is not sprinting");
    Put(walking, 0xA8, player.data());
    Put(walking, 0x90, nullptr);
    Check(!decima::FlagsOfSprintingState(walking.data()), "nor one without a player to hold the flags");
    Put(walking, 0x90, holder.data());
    Put(player, 0x34C, std::int32_t{0});

    Put(action, 0x38, nullptr);
    Check(!decima::FlagsOfPickupButton(action.data()) && !decima::FlagsOfPickupButton(nullptr),
          "a pick-up for nobody has no flags");
    Put(action, 0x38, player.data());
    Put(collect, 0x18, nullptr);
    Check(!decima::FlagsOfCollect(collect.data()), "a part that collects for nobody has no flags");
    Put(collect, 0x18, player.data());
    {
        const decima::LookingAroundAside aside(flags);
        Check(*flags == 0x18, "the flag is down while the action asks, and the others stay");
        InterlockedOr(flags, 1);
    }
    Check(*flags == 0x1D, "it is up again afterwards, with what changed meanwhile");
    *flags = 0x18;
    { const decima::LookingAroundAside aside(flags); }
    Check(*flags == 0x18, "a flag that was down stays down");
    { const decima::LookingAroundAside aside(nullptr); }
    Put(holder, 0x2A8, nullptr);
    Check(!decima::PlayerFlags(mode.data()) && !decima::FlagsOfAction(action.data()) && !decima::FlagsOfAction(nullptr) &&
              !decima::FlagsOfPickup(part.data()) && !decima::FlagsOfPickup(nullptr) && !decima::FlagsOfCollect(nullptr) &&
              !decima::FlagsOfBackpackState(backpack.data()) && !decima::FlagsOfBackpackState(nullptr),
          "a player that is not there has no flags");
}
