#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>

#include "loader/live/command.h"
#include "core/support_grip.h"
#include "ds2/arm_sample_trial.h"

namespace {

void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "arm probe: %.*s\n", static_cast<int>(why.size()), why.data());
    std::exit(1);
}

void RetargetTrial() {
    using namespace ds2;
    const auto neutral = ParseArmPacket("42 999 0 0 0 0 0 0 1 -0.2 -0.3 -0.25 0 0 0 1 0 0 0 0.2 -0.3 -0.25 0 0 0 1 0 0.5 1");
    const auto mixed = ParseArmPacket("42 1020 lost -0.12 -0.2 -0.25 0 0 0 1 1 0 0 lost");
    const auto none = ParseArmPacket("42 1030 neutral");
    Check(neutral && mixed && none && mixed->grips[0] && !mixed->grips[1] && !none->grips[0] && !none->grips[1],
          "parse both supported loss forms and a partly tracked grip");
    Check(neutral->head && !mixed->head, "the head comes first, and may be lost like a hand");
    Check(!ParseArmPacket("42 1000 nan 0 0 0 0 0 1 lost lost") && !ParseArmPacket("42 1000 lost nan 0 0 0 0 0 1 0 0 0 lost") && !ParseArmPacket("42 1000 lost 0 0 0 0 0 0 0.5 0 0 0 lost") &&
          !ParseArmPacket("42 1000 lost 0 0 0 lost") && !ParseArmPacket("42 1000 lost lost 1 2") &&
          !ParseArmPacket("42 1000 lost 0 0 0 0 0 0 1 lost") && !ParseArmPacket("42 1000 lost 0 0 0 0 0 0 1 0 1.5 0 lost") &&
          !ParseArmPacket("42 1000 lost 0 0 0 0 0 0 1 0 0 nan lost") && !ParseArmPacket("42 1000 lost lost lost extra"), "reject malformed packets in their entirety");

    decima::ArmPoseSample pose{{123, 10, {1, 2, 3, 6, 7, 8}}, {}};
    for (std::size_t side = 0; side < 2; ++side) {
        const auto x = side == 0 ? -0.18f : 0.18f;
        pose.joints[side * 3].model = {x, 0, 1.30f};
        pose.joints[side * 3 + 1].model = {x, 0, 1.02f};
        pose.joints[side * 3 + 2].model = {x, 0.24f, 1.02f};
    }
    const ArmAnchor anchor{{0, 0.1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    const auto follows = [&](const std::optional<RetargetedArm>& arm, const std::optional<core::Pose>& grip) {
        return arm && grip && core::Length(arm->ik.solved_wrist - core::Vec3{grip->position.x, 0.1f - grip->position.z, 1.6f + grip->position.y}) < 0.081f;
    };
    Check(ParseArmDuration("") == 5000 && ParseArmDuration(" 120000") == 120000 && !ParseArmDuration(" 0") &&
          !ParseArmDuration(" 120001") && !ParseArmDuration(" 10 10") && !ParseArmDuration("x"), "a run lasts up to two minutes");
    ArmSampleTrial trial;
    Check(trial.Submit(*neutral, 1000) == ArmPacketReply::Expired, "an inactive trial refuses any packet");
    Check(!trial.Begin(1000, 42, 0) && !trial.Begin(1000, 42, 120'001) && trial.Begin(1000, 42, 5000) &&
          !trial.Begin(1000, 43, 5000) && trial.id() == 42, "one explicit trial owns input for the requested time");
    Check(trial.Submit(*mixed, 1000) == ArmPacketReply::Stale, "a packet from the future is stale");
    Check(trial.Submit(*neutral, 1000) == ArmPacketReply::Accepted && trial.Submit(*neutral, 1000) == ArmPacketReply::Stale,
          "accept a fresh sample once");
    Check(trial.Observe(pose, anchor, {}, 1000) && follows(trial.report().current->arms[0], neutral->grips[0]) &&
          follows(trial.report().current->arms[1], neutral->grips[1]), "the first sample puts both hands on their controllers");
    const auto curl = [&](std::size_t side) { return trial.report().current->curls[side]; };
    Check(curl(1).index == 0 && curl(1).grip == 0.5f && curl(1).thumb == 1, "the first sample closes the fingers as far as the controller says");
    Check(trial.Submit(*mixed, 1020) == ArmPacketReply::Accepted && trial.report().current &&
          !trial.report().current->arms[1], "losing one grip clears its current result immediately");
    Check(trial.Observe(pose, anchor, {}, 1020) && follows(trial.report().current->arms[0], mixed->grips[0]) &&
          !trial.report().current->arms[1], "the retained grip moves while the lost grip stays undriven");
    Check(curl(0).index > 0.2f && curl(0).index < 0.6f, "a pulled trigger does not throw the finger shut in one frame");

    Check(trial.report().current->own[0] == 1, "empty hands have the player's fingers");
    Check(trial.Observe(pose, anchor, {true, false}, 1030) && trial.report().current->own[0] < 1 && trial.report().current->own[0] > 0.5f &&
          trial.report().current->own[1] == 1, "a hand that takes hold of something passes to the game bit by bit");

    auto recovered = *mixed;
    recovered.tick = 1040;
    recovered.grips[1] = core::Pose{{}, {0.3f, -0.1f, -0.3f}};
    Check(trial.Submit(recovered, 1040) == ArmPacketReply::Accepted && trial.Observe(pose, anchor, {}, 1040) &&
          follows(trial.report().current->arms[1], recovered.grips[1]), "a recovered hand returns to its controller");
    Check(trial.Refresh(1190) && !trial.report().current && trial.report().last &&
          trial.Submit(recovered, 1190) == ArmPacketReply::Stale, "strict 150 ms expiry preserves only history");
    Check(!trial.Observe(pose, anchor, {}, 1190), "no pose follows an expired sample");
    recovered.tick = 1191;
    Check(trial.Submit(recovered, 1191) == ArmPacketReply::Accepted && trial.Observe(pose, anchor, {}, 1191),
          "accept a new sample following a tracking gap");
    recovered.tick = 1300;
    Check(trial.Submit(recovered, 1300) == ArmPacketReply::Accepted && trial.Refresh(1341) && !trial.report().current,
          "fresh controller input cannot renew the lifetime of an old solved pose");
    trial.ModelUnavailable();
    Check(!trial.report().current && trial.report().last, "an unavailable native pose invalidates both live results");
    Check(!trial.End(43) && trial.Refresh(6299) && !trial.Refresh(6300) && !trial.report().current,
          "a wrong lease cannot end the trial, and it expires exactly its length after the last sample");
    Check(trial.Begin(6301, 42, 1000) && trial.id() > 42 && trial.Submit(recovered, 6301) == ArmPacketReply::Expired,
          "old lease input cannot survive a new lease");

    ArmSampleTrial low;
    auto feet = *neutral;
    feet.tick = 7000;
    feet.grips = {std::nullopt, core::Pose{{}, {0.3f, -2.7f, -0.3f}}};  // the right one put down far below, where no arm goes
    Check(low.Begin(7000, 42, 1000) && low.Submit(feet, 7000) == ArmPacketReply::Accepted && low.Observe(pose, anchor, {}, 7000) &&
              low.report().current->grips[1] && !low.report().current->grips[0] &&
              core::Length(*low.report().current->grips[1] - core::Vec3{0.3f, 0.4f, -1.1f}) < 0.001f &&
              core::Length(low.report().current->arms[1]->ik.solved_wrist - *low.report().current->grips[1]) > 0.3f,
          "the report says where a controller is, also where the arm cannot reach");

    // With a gun out, the left grip takes the gun only when it closes near it; then the hand holds it until the grip opens.
    ArmSampleTrial armed;
    const Equipment pistol{1, decima::WeaponGrip::Pistol}, cord{2, decima::WeaponGrip::Cord};
    auto held = *neutral;
    held.tick = 8000;
    held.grips[0] = core::Pose{{}, {-0.3f, -0.5f, 0}};  // the left controller low at the side, far from the gun
    held.curls[0].grip = 1;
    const auto beside = core::SupportGrip(*held.grips[1], false);
    Check(armed.Begin(8000, 42, 1000) && armed.Submit(held, 8000) == ArmPacketReply::Accepted &&
              armed.Observe(pose, anchor, {}, 8000, pistol) && follows(armed.report().current->arms[0], held.grips[0]) && !armed.Supporting(),
          "a left grip closed away from a drawn pistol leaves the hand with its controller");
    held.tick = 8005;
    held.grips[0] = core::Pose{{}, beside.position + core::Vec3{0, 0.05f, 0}};  // brought 5 cm from where it would hold the gun
    Check(armed.Submit(held, 8005) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {}, 8005, pistol) && !armed.Supporting(),
          "a grip that was closed away and is only brought near does not take the gun");
    held.tick = 8010;
    held.curls[0].grip = 0;  // opened there
    Check(armed.Submit(held, 8010) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {}, 8010, pistol) && !armed.Supporting(),
          "an open hand near the gun does not hold it");
    held.tick = 8020;
    held.curls[0].grip = 1;
    Check(armed.Submit(held, 8020) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {}, 8020, pistol) && armed.Supporting() &&
              follows(armed.report().current->arms[0], beside),
          "closed near the gun, it takes it, beside the right hand");
    held.tick = 8021;
    held.curls[0].grip = 0;
    Check(armed.Submit(held, 8021) == ArmPacketReply::Accepted, "accept an opening before the next model pose");
    held.tick = 8022;
    held.curls[0].grip = 1;
    held.grips[0]->position = {-0.3f, -0.5f, 0};
    Check(armed.Submit(held, 8022) == ArmPacketReply::Accepted, "accept a rapid regrip away from the support");
    held.tick = 8023;
    held.grips[0] = beside;
    Check(armed.Submit(held, 8023) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {}, 8023, pistol) && !armed.Supporting(),
          "rapid opening and closing away breaks support even when the next model pose sees the hand near the gun again");
    held.tick = 8024;
    held.curls[0].grip = 0;
    Check(armed.Submit(held, 8024) == ArmPacketReply::Accepted, "accept another opening before the next model pose");
    held.tick = 8025;
    held.curls[0].grip = 1;
    Check(armed.Submit(held, 8025) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {}, 8025, pistol) && armed.Supporting(),
          "rapid opening and closing at the support catches the gun again");
    Check(armed.Observe(pose, anchor, {}, 8025, {3, pistol.grip}) && !armed.Supporting(),
          "a different firearm cannot inherit support from the last one");
    Check(armed.Observe(pose, anchor, {}, 8025) && follows(armed.report().current->arms[0], held.grips[0]) && !armed.Supporting(),
          "and without a weapon the left hand stays with its controller");
    held.grips[0]->position = {-0.2f, -0.3f, -0.25f};
    const auto squeeze = [&](std::uint64_t t, float grip, Equipment item) {
        held.tick = t;
        held.curls[0].grip = grip;
        Check(armed.Submit(held, t) == ArmPacketReply::Accepted && armed.Observe(pose, anchor, {false, true}, t, item),
              "the hands are tracked");
        return armed.Supporting();
    };
    Check(!squeeze(8030, 1, cord), "a grip held on entry cannot pull the cord");
    Check(!squeeze(8040, 0, cord) && squeeze(8140, 1, cord), "a fresh close can take the loose end far from the right hand");
    Check(follows(armed.report().current->arms[0], held.grips[0]) && armed.report().current->own[0] < 0.4f,
          "the left hand keeps its own place and the fingers of the native hold");
    Check(!squeeze(8150, 0, cord), "release drops support");
    held.grips[0] = beside;
    Check(!squeeze(8170, 0, {7}) && !squeeze(8180, 1, {7}), "an unknown item has no pistol grip");
}

void SupportFollowsThePosedGun() {
    using namespace ds2;
    decima::ArmPoseSample pose{{123, 10, {1, 2, 3, 6, 7, 8}}, {}};
    for (std::size_t side = 0; side < 2; ++side) {
        auto* arm = &pose.joints[side * 3];
        const float x = side == 0 ? -0.18f : 0.18f;
        const float y = side == 0 ? 0.21f : 0;
        arm[0].model = {x, y, 1.30f};
        arm[1].model = {x, y, 1.02f};
        const auto wrist = arm[2].model = {x, y + 0.24f, 1.02f};
        pose.hands[side] = decima::ArmPoseSample::Hand{wrist + core::Vec3{0, .09f, .03f}, wrist + core::Vec3{0, .10f, 0},
                                                     wrist + core::Vec3{0, .08f, -.04f}, {}};
    }
    const ArmAnchor anchor{{0, 0.1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    const auto in_model = [](core::Vec3 xr) { return core::Vec3{xr.x, -xr.z, xr.y}; };
    const auto in_xr = [](core::Vec3 model) { return core::Vec3{model.x, model.z, -model.y}; };
    constexpr core::Quat kGrip{0.5f, 0.5f, -0.5f, 0.5f};  // pitch 90 and yaw 90: the barrel points across the chest
    const auto wrist_at_zero = anchor.eyes + in_model(core::Vec3{.10f, -.20f, 0} - core::Rotate(kGrip, {-.03f, -.08f, 0}));
    const auto reach = wrist_at_zero - pose.joints[3].model;
    constexpr auto max_distance = (.28f + .24f) * .9999f;
    const auto edge = reach.y - std::sqrt(max_distance * max_distance - reach.x * reach.x - reach.z * reach.z);
    for (const auto kind : {decima::WeaponGrip::Pistol, decima::WeaponGrip::LongGun}) {
        ArmSampleTrial trial;
        const Equipment equipment{1, kind};
        ArmPacket packet{42, 9000};
        packet.grips[1] = core::Pose{kGrip, {0.10f, -0.20f, -0.85f}};
        const auto hold = [&](float closure) {
            auto& right = *packet.grips[1];
            packet.grips[0] = core::SupportGrip(right, kind == decima::WeaponGrip::LongGun);
            packet.curls[0].grip = closure;
            Check(trial.Submit(packet, packet.tick) == ArmPacketReply::Accepted && trial.Observe(pose, anchor, {}, packet.tick, equipment),
                  "both hands have a fresh model pose");
            ++packet.tick;
        };
        Check(trial.Begin(packet.tick, packet.id, 1000), "begin a fresh firearm support trial");
        hold(0);
        hold(1);
        core::Vec3 last{};
        for (const float distance : {-0.85f, edge - .001f, edge + .001f, -0.36f}) {
            packet.grips[1]->position.z = distance;
            hold(1);
            const auto& arms = trial.report().current->arms;
            Check(trial.Supporting() && arms[0] && arms[1], "the closed grip keeps the same support through the stretch");
            const auto& right = *packet.grips[1];
            const auto wanted = anchor.eyes + in_model(right.position - core::Rotate(right.orientation, {-.03f, -.08f, 0}));
            const auto drift = arms[1]->ik.solved_wrist - wanted;
            Check(core::Length(drift) < .0001f, "the right wrist is at its own grip on both sides of the arm's own length");
            auto left = *packet.grips[0];
            left.position = left.position + in_xr(drift);
            const auto expected = ReachGrips(pose, anchor, {left, std::nullopt});
            Check(expected[0] && core::Length(arms[0]->ik.solved_wrist - expected[0]->ik.solved_wrist) < .0001f,
                  "support follows the held firearm's actual right wrist, including on return from the reach limit");
            if (distance == edge + .001f) Check(core::Length(arms[0]->ik.solved_wrist - last) < .01f,
                                                "the supporting wrist does not jump as the weapon leaves the reach limit");
            last = arms[0]->ik.solved_wrist;
        }
        hold(0);
        packet.curls[0].index = 1;
        hold(1);
        const auto braced = trial.report().current->arms;
        const auto slide = [&](float metres) {
            auto& left = packet.grips[0];
            left = core::SupportGrip(*packet.grips[1], kind == decima::WeaponGrip::LongGun);
            left->position = left->position + core::Rotate(kGrip, {0, metres, 0});
            Check(trial.Submit(packet, packet.tick) == ArmPacketReply::Accepted &&
                  trial.Observe(pose, anchor, {}, packet.tick, equipment) && trial.Supporting(), "stroke retains support");
            ++packet.tick;
            const auto& moved = trial.report().current->arms;
            Check(core::Length(moved[1]->ik.solved_wrist - braced[1]->ik.solved_wrist) < .001f,
                  "the support stroke cannot move the shooting wrist");
            return core::Length(moved[0]->ik.solved_wrist - braced[0]->ik.solved_wrist);
        };
        Check(slide(.007f) < .001f, "small resting movements keep the supporting hand steady");
        const bool rifle = kind == decima::WeaponGrip::LongGun;
        const auto draw = slide(.13f);
        Check(rifle ? draw > .10f && draw < .14f : draw < .001f, "only the long gun shows the fore-end pull");
        Check(slide(.28f) <= .141f, "the virtual support stops short of the firing hand");
        Check(slide(0) < .001f, "return the palm to the fore-end before opening");
        packet.curls[1].index = .8f;
        Check(slide(.13f) < .001f, "no reload animation on the firing trigger");
        hold(0);
        packet.curls[0].index = packet.curls[1].index = 0;
        hold(1);
        const auto neutral = trial.report().current->arms[1]->ik.hand.rotation;
        const auto direction = core::Rotate(kGrip, {.15f, 0, 0});
        packet.grips[0]->position = packet.grips[0]->position + direction;
        const auto moved = [&] {
            for (int i = 0; i < 40; ++i) {
                packet.tick += 10;
                Check(trial.Submit(packet, packet.tick) == ArmPacketReply::Accepted &&
                      trial.Observe(pose, anchor, {}, packet.tick, equipment), "a stable grip reaches the model");
            }
            return trial.report().current->arms[1]->ik.hand.rotation;
        };
        const auto displacement = [&](core::Quat other) {
            const auto relative = core::Multiply(other, core::Conjugate(neutral));
            return core::Length(core::Rotate(relative, in_model(core::Rotate(kGrip, {0, -1, 0}))) -
                                in_model(core::Rotate(kGrip, {0, -1, 0})));
        };
        Check(rifle ? displacement(moved()) > .15f : displacement(moved()) < .001f,
              "only a supported long gun follows a sideways movement of the physical support hand");
        packet.curls[0].grip = 0;
        Check(displacement(moved()) < .01f, "opening the support returns to the one-handed orientation");
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    using namespace ds2vr;
    Check(argc == 3 && LoadLibraryW(argv[1]), "the stand-in Steam DLL loads");
    const auto folder = std::filesystem::current_path() / ("arm-probe-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    const auto dll = folder / "mod.dll";
    std::filesystem::copy_file(argv[2], dll, std::filesystem::copy_options::overwrite_existing);
    Log log;
    Check(log.Open(folder.wstring()), "the stand-in log opens");
    auto& host = *new Host(log, folder.wstring(), {}, {});
    Reloader reloader(host, dll);
    Live live{host, reloader};
    std::string why;
    Check(reloader.Load(dll, why), why);
    const auto hooks = host.Now().hooks;
    const auto has = [&](const char* request, std::string_view expected) {
        return Respond(live, request).find(expected) != std::string::npos;
    };
    Check(has("help", "\"arms\":"), "the development command is registered");
    Check(has("arms", "\"armed\": false") && has("arms", "\"last\": null") && host.Now().hooks == hooks,
          "the fresh mod has no arm hook or sample");
    Check(has("arms", "\"readback_current\": false"), "a missing readback is never reported as the current solved pose");
    Check(has("arms unrecognized", "\"ok\": false") && host.Now().hooks == hooks, "a bad request leaves the probe idle");
    Check(has("arms start", "type records are unavailable") && host.Now().hooks == hooks,
          "explicit start fails closed on a process without the verified build");
    Check(has("arms begin", "type records are unavailable") && host.Now().hooks == hooks,
          "a retarget command shares the native probe preflight");
    Check(has("arms begin 120001", "1 to 120000 milliseconds") && has("arms begin 60000", "type records are unavailable"),
          "a longer run needs a valid length and the same preflight");
    Check(has("arms sample 1 100 lost lost 0 0 0 0 0 0 1 0 0 0", "\"expired\": true"), "an unsolicited input cannot arm the retarget trial");
    Check(has("arms sample 1 100 lost nan 0 0 0 0 0 1 0 0 0 lost", "invalid arm sample"), "reject non-finite controller input");
    Check(has("arms sample 1 100 0 1.2 0 0 0 0 1 0.1 0.2 -0.3 0 0 0 1 0 1 0.25 0.1 0.2 -0.3 0 0 0 1 1 0 0", "\"expired\": true"), "the head and two complete hands fit one command");
    Check(has("arms end 1", "\"ok\": true"), "a late end is harmless");
    Check(has("arms index", "\"available\": false") && host.Now().hooks == hooks,
          "index telemetry without a live matched hand cannot install a hook or invent a measurement");
    Check(has("arms stop", "\"armed\": false") && has("arms", "\"sampled\": 0"), "stop is harmless before a sample");
    Check(reloader.Load(dll, why), why);
    Check(has("arms", "\"armed\": false") && has("arms", "\"last\": null"), "a reload starts with an empty report");
    RetargetTrial();
    SupportFollowsThePosedGun();
}
