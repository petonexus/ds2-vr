#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>

#include "decima/view_source.h"
#include "ds2/head_pulse.h"

namespace {

void Check(bool pass, const char* detail) {
    if (pass) return;
    std::fprintf(stderr, "FAIL: %s\n", detail);
    std::exit(1);
}

void CopyKeepsNativeFrustumBytes() {
    std::array<std::byte, 0x60> native;
    native.fill(std::byte{0x57});
    const auto put = [&](std::size_t offset, const auto& value) {
        std::memcpy(native.data() + offset, &value, sizeof(value));
    };
    put(0, std::array{10000000.0, -3900.125, 120.5});
    put(0x18, std::array{1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f});
    put(0x40, std::array{0.2f, 10000.f, 0.08f, -0.08f, -0.2f, 0.2f});
    put(0x58, std::int32_t{0});
    const auto untouched = native;
    auto pitched = native;
    const std::array basis{1.f, 0.f, 0.f, 0.f, 0.8f, -0.6f, 0.f, 0.6f, 0.8f};
    std::memcpy(pitched.data() + 0x18, basis.data(), sizeof basis);
    constexpr float s = 0.70710678f;
    for (const auto sign : {-1.f, 1.f}) {
        const auto side = decima::CopyFrustumWithHeadPose(pitched.data(), {{0, sign * s, 0, s}, {}});
        Check(side && std::abs(side->view.axis_right[2]) < 1e-6f &&
              std::abs(side->view.axis_forward[2] + 0.6f) < 1e-6f &&
              std::abs(side->view.axis_forward[0] + sign * 0.8f) < 1e-6f,
              "a side glance keeps a tilted native camera's pitch without introducing roll");
    }
    const auto roll = decima::CopyFrustumWithHeadPose(pitched.data(), {{0, 0, s, s}, {}});
    Check(roll && std::abs(roll->view.axis_right[2] - 0.8f) < 1e-6f, "keep deliberate head roll");

    const auto request = ds2::ParseHeadPulse("+5 0 0 0.01 0.03 0.02 1000");
    Check(request.has_value(), "accept yaw at the limit and a small three-axis pose");
    const auto changed = decima::CopyFrustumWithHeadPose(native.data(), request->delta);
    Check(changed.has_value() && native == untouched, "construct only a copy of the input");
    Check(std::memcmp(native.data() + 0x3C, changed->bytes.data() + 0x3C, 0x60 - 0x3C) == 0,
          "retain every non-pose byte including padding and the clipping distances");
    const auto actual = decima::ReadViewFrustum(changed->bytes.data());
    Check(actual == changed->view && actual->axis_forward[0] > 0.08f, "positive yaw turns toward native right");
    Check(std::abs(actual->position[0] - 10000000.01) < 1e-8 &&
          std::abs(actual->position[1] + 3900.105) < 1e-8 && std::abs(actual->position[2] - 120.53) < 1e-8,
          "retain double world position with local right, up and forward offsets");

    auto neutral = *decima::ReadViewFrustum(native.data());
    neutral.position[2] = 121.72;
    neutral.right = 0.3f;
    const auto moved = decima::CopyFrustumWithHeadPose(pitched.data(), request->delta, &neutral);
    Check(moved && std::abs(moved->view.position[2] - 121.75) < 1e-8 && std::abs(moved->view.axis_forward[2]) < 1e-6f &&
              moved->view.right == 0.3f && std::memcmp(pitched.data() + 0x3C, moved->bytes.data() + 0x3C, 0x54 - 0x3C) == 0,
          "with a neutral view the head moves from there, with its lens, and the clipping distances stay the game's");

    put(0x18, std::array{1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f});
    Check(!decima::CopyFrustumWithHeadPose(native.data(), request->delta), "reject a degenerate native basis");
}

void LimitsAndExpiry() {
    Check(!ds2::ParseHeadPulse("5.5 0 0 0 0 0 1000"), "reject yaw exceeding five degrees");
    Check(!ds2::ParseHeadPulse("5 5 0 0 0 0 1000"), "limit the combined rotation");
    Check(!ds2::ParseHeadPulse("0 0 0 0.04 0.04 0 1000"), "limit the combined translation");
    Check(!ds2::ParseHeadPulse("0 0 0 0 0 0 2001") && !ds2::ParseHeadPulse("0 0 0 0 0 0 99"),
          "reject durations outside the supervised pulse bounds");
    Check(!ds2::ParseHeadPulse("0 nan 0 0 0 0 1000"), "reject non-finite input");

    const auto request = ds2::ParseHeadPulse("-5 0 0 0 0 0 500");
    Check(request.has_value(), "accept negative yaw at the limit");
    ds2::HeadPulse pulse;
    const auto longer = ds2::ParseHeadPulse("-5 0 0 0 0 0 1000");
    pulse.Start(*longer, 1000);
    Check(pulse.Active(1000) && !pulse.Ready(1000), "the request waits for a first-person game callback");
    pulse.Context(1, 1001);
    Check(pulse.Ready(1334), "a game that draws three pictures a second keeps the head from one to the next");
    Check(pulse.Ready(1501), "a fresh game callback permits the trial");
    Check(!pulse.Ready(1502) && !pulse.Active(1502), "stale context ends the trial rather than resuming later");
    pulse.Context(1, 1503);
    Check(!pulse.Active(1503), "a new context alone cannot rearm the trial");
    pulse.Start(*request, 1200);
    pulse.Context(1, 1600);
    Check(pulse.Ready(1699) && !pulse.Ready(1700), "the deadline expires even with fresh context");
    pulse.Start(*request, 1800);
    pulse.Context(1, 1800);
    pulse.Context(2, 1850);
    Check(!pulse.Active(1850), "another camera service cannot inherit the pulse");
}

void StreamOrderingAndReturn() {
    using ds2::HeadReply;
    Check(ds2::ParseHeadDuration("120000") == 120000 && !ds2::ParseHeadDuration("120001"),
          "a head lease is capped at two minutes");
    Check(ds2::ParseHeadId("15") == 15 && !ds2::ParseHeadId("15 extra"), "read only the requested lease id");
    Check(!ds2::ParseHeadPacket("1 1000 1 0 0 0 0") && !ds2::ParseHeadPacket("1 1000 1 neutral extra"),
          "reject nonunit quaternions and malformed neutral packets");
    const auto negative_identity = ds2::ParseHeadPacket("1 1000 1 0 0 0 -1");
    Check(negative_identity && negative_identity->pose->orientation.w == 1, "both forms of the neutral quaternion agree");
    Check(ds2::ParseHeadPacket("1 1000 1 0 0 0 1 0.01 0.02 -0.03").has_value(),
          "the head packet accepts three optional OpenXR translations");

    ds2::HeadPulse head;
    head.Begin(1000, 1000);
    Check(!head.Delta(1000), "a lease without any samples leaves the camera alone");
    head.Context(7, 1000);
    const auto turn = ds2::ParseHeadPacket("1 1001 1 0 -0.70710678 0 0.70710678");
    Check(turn && head.Submit(*turn, 1001) == HeadReply::Accepted, "accept an in-order normalized packet");
    const auto pose = head.Delta(1050);
    const float cap = std::sin(90 * std::numbers::pi_v<float> / 360);
    Check(pose && std::abs(pose->orientation.y + cap) < 1e-6f && core::Length(pose->position) == 0,
          "allow a quarter turn without any stick or body motion");
    const auto wide = ds2::ParseHeadPacket("1 1040 2 0.5 -0.5 0.5 0.5"), behind = ds2::ParseHeadPacket("1 1040 2 0 1 0 0");
    Check(wide && wide->pose && std::abs(wide->pose->orientation.w - 0.5f) < 1e-6f &&
          std::abs(wide->pose->orientation.y + 0.5f) < 1e-6f && behind && behind->pose &&
          std::abs(behind->pose->orientation.y - 1) < 1e-6f, "the player may look anywhere, even behind");
    const auto left = ds2::ParseHeadPacket("1 1040 2 0 0.3826834324 0 0.9238795325");
    Check(left && left->pose && std::abs(left->pose->orientation.y - 0.3826834324f) < 1e-6f,
          "a forty-five degree glance is not compressed");
    Check(head.Submit(*turn, 1100) == HeadReply::Stale, "a duplicate packet cannot extend the TTL");
    Check(head.Submit({1, 1101, turn->pose, 0, 2}, 1100) == HeadReply::Stale, "a future tick is rejected");
    Check(head.Submit({1, 1010, turn->pose, 0, 3}, 1160) == HeadReply::Stale, "a packet is stale at 150 ms");
    Check(head.Submit({2, 1100, turn->pose}, 1100) == HeadReply::Expired,
          "only the current session can control the camera");
    Check(head.Delta(1150) && head.Delta(1500) && std::abs(head.Delta(1500)->orientation.y + cap) < 1e-6f &&
              std::abs(head.Delta(1550)->orientation.y) < cap && !head.Delta(1601) && head.Active(1601),
          "stale input keeps the whole turn for half a second from its sample time, then fades and leaves the lease open");

    Check(head.Submit({1, 1252, turn->pose, 0, 4}, 1252) == HeadReply::Accepted, "fresh input resumes the lease");
    Check(head.Submit({1, 1260, std::nullopt, 0, 5}, 1260) == HeadReply::Accepted &&
              head.Submit({1, 1290, std::nullopt, 0, 6}, 1290) == HeadReply::Accepted,
          "the stream accepts neutral without ending");
    Check(head.Delta(1280) && head.Delta(1440) && !head.Delta(1460), "repeated neutral does not postpone the return");

    Check(head.Submit({1, 1400, turn->pose, 0, 7}, 1400) == HeadReply::Accepted, "restart orientation within the lease");
    head.End(99, 1401);
    Check(head.Delta(1401).has_value(), "another lease id cannot end the current lease");
    head.End(1, 1410);
    Check(head.Submit({1, 1411, turn->pose, 0, 8}, 1411) == HeadReply::Expired && head.Delta(1460),
          "no samples are accepted while a normal end is returning to neutral");
    head.End(1, 1500);
    Check(!head.Active(1510) && !head.Delta(1510), "ending again does not extend the gradual return");
}

void SimultaneousPoseAndNeutral() {
    const auto packet = ds2::ParseHeadPacket("1 1010 1 0 -0.70710678 0 0.70710678 0.3 -0.4 -1.2");
    Check(packet && packet->pose, "parse rotation and XYZ from one packet");
    const auto offset = packet->pose->position;
    Check(std::abs(std::hypot(offset.x, offset.z) - 0.5f) < 1e-6f && std::abs(offset.z + 4 * offset.x) < 1e-6f &&
          offset.y == -0.4f, "a lean is limited along the floor and cannot shorten a bend");
    const auto floor = ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0 -1.05 -0.55");
    Check(floor && floor->pose && core::Length(floor->pose->position - core::Vec3{0, -1.05f, -0.5f}) < 1.e-6f,
          "reaching the floor keeps the height of the room");
    const auto low = ds2::ParseHeadPacket("1 1010 1 0 0 0 1 -0.1 -30 0.1");
    const auto high = ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0 3 0");
    Check(low && low->pose && high && high->pose && low->pose->position.y == -1.25f && high->pose->position.y == .5f &&
              low->pose->position.x == -.1f, "excessive vertical shifts remain bounded independently of the floor position");
    const auto lean = ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0.25 -0.1 0.2");
    Check(lean && lean->pose && core::Length(lean->pose->position - core::Vec3{0.25f, -0.1f, 0.2f}) < 1e-6f,
          "a lean inside the limit stays exact");
    Check(std::abs(packet->pose->orientation.y + std::sin(90 * std::numbers::pi_v<float> / 360)) < 1e-6f,
          "a full side glance is independent of the lean limit");
    Check(!ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0.02 0.03") &&
              !ds2::ParseHeadPacket("1 1010 1 0 0 0 1 NaN 0 0") &&
              !ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0 0 0 0 0") && !ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0 0 0 181"),
          "reject partial, nonfinite or extra coordinates");
    const auto stepped = ds2::ParseHeadPacket("1 1010 1 0 0 0 1 0 0 0 -135");
    ds2::HeadPulse turning;
    turning.Begin(1000, 1000);
    Check(stepped && stepped->turned == -135 && turning.Submit(*stepped, 1010) == ds2::HeadReply::Accepted &&
              turning.turned() == -135, "a packet says how far the stick has turned the player");
    turning.Submit({1, 1020, std::nullopt, 0, 2}, 1020);
    Check(turning.turned() == -135, "losing the head does not turn the player back");

    ds2::HeadPulse head;
    head.Begin(1000, 1000);
    Check(head.Submit(*packet, 1010) == ds2::HeadReply::Accepted, "accept the simultaneous pose");
    const auto kept = head.Delta(1509);
    Check(kept && core::Length(kept->position - offset) < 1e-6f && kept->orientation.y == packet->pose->orientation.y,
          "rotation and position are kept together");
    const auto fading = head.Delta(1560);
    Check(fading && core::Length(fading->position - offset * 0.5f) < 1e-6f &&
          std::abs(fading->orientation.y) < std::abs(packet->pose->orientation.y),
          "age rotation and position together, including the neutral fade");
    Check(!head.Delta(1610), "a single stale packet cannot leave positional drift");

    const auto position_only = ds2::ParseHeadPacket("1 1280 2 0 0 0 1 0 0.025 0");
    Check(position_only && head.Submit(*position_only, 1280) == ds2::HeadReply::Accepted,
          "a centered orientation can still move the head");
    const auto translated = head.Delta(1280);
    Check(translated && translated->position.y == 0.025f && translated->orientation.w == 1,
          "position-only tracking reaches the frustum");
    Check(head.Submit({1, 1290, std::nullopt, 0, 3}, 1290) == ds2::HeadReply::Accepted,
          "an explicit neutral clears both members");
    const auto returning = head.Delta(1440);
    Check(returning && returning->position.y == 0.0125f && !head.Delta(1490),
          "explicit neutral returns translation to zero without a residual transform");

    const auto rotation_only = ds2::ParseHeadPacket("1 1400 4 0 0.035 0 0.999387312");
    Check(rotation_only && head.Submit(*rotation_only, 1400) == ds2::HeadReply::Accepted,
          "an older rotation-only packet reconnects");
    const auto legacy = head.Delta(1400);
    Check(legacy && core::Length(legacy->position) == 0, "rotation-only packets never inherit XYZ");
}

// The headset's tick moves in steps of 16 ms and it draws every 11 ms, so a third of its heads share a tick with the one
// before. The serial tells them apart, and says which one the camera takes.
void TwoHeadsInOneTick() {
    using ds2::HeadReply;
    const auto first = ds2::ParseHeadPacket("1 1016 41 0 0.0871557 0 0.9961947");
    const auto second = ds2::ParseHeadPacket("1 1016 42 0 0.1736482 0 0.9848078");
    Check(first && second && first->serial == 41 && second->serial == 42, "a packet names its head by a serial after the tick");
    Check(!ds2::ParseHeadPacket("1 1016 0 0 0 0 1") && !ds2::ParseHeadPacket("1 1016 0 0 0 1"),
          "a serial of 0, or none, names no head");
    ds2::HeadPulse head;
    head.Begin(1000, 1000);
    Check(head.Submit(*first, 1020) == HeadReply::Accepted && head.Submit(*second, 1027) == HeadReply::Accepted,
          "two heads stamped in the same tick are both taken");
    const auto pose = head.Delta(1030);
    Check(head.Serial(1030) == 42 && pose && std::abs(pose->orientation.y - 0.1736482f) < 1e-6f,
          "the camera takes the second, and names it");
    Check(head.Submit(*first, 1030) == HeadReply::Stale, "an older head is stale though its tick is the same");
    Check(head.Serial(1016 + 150) == 0 && head.Delta(1016 + 150), "a head that has begun to fade is no longer the one sent");
}

void ExpiryAndContextLoss() {
    ds2::HeadPulse head;
    head.Begin(200, 1000);
    head.Context(7, 1180);
    const auto packet = ds2::ParseHeadPacket("1 1180 1 0 0.035 0 0.999387312");
    Check(packet && head.Submit(*packet, 1180) == ds2::HeadReply::Accepted, "a sample renews the lease");
    Check(head.Active(1379) && !head.Active(1500), "which ends by itself once the samples stop");

    head.Begin(100, 3000);
    head.Context(7, 3010);
    Check(head.Submit({2, 3010, packet->pose}, 3010) == ds2::HeadReply::Accepted && head.Active(3110) && head.Delta(3110),
          "the lease deadline starts a gradual return");
    head.Context(0, 3111);
    Check(!head.Active(3111) && !head.Delta(3111), "a lost camera context cancels the return immediately");

    head.Begin(200, 4000);
    head.Context(7, 4190);
    Check(head.Submit({3, 4190, packet->pose}, 4190) == ds2::HeadReply::Accepted,
          "a new lease gets a new id with independent timestamps");
    Check(!head.Active(4490) && !head.Delta(4490), "a missing frame cannot delay the absolute return deadline");
}

}  // namespace

int main() {
    CopyKeepsNativeFrustumBytes();
    LimitsAndExpiry();
    StreamOrderingAndReturn();
    SimultaneousPoseAndNeutral();
    TwoHeadsInOneTick();
    ExpiryAndContextLoss();
}
