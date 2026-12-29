// One stroke of the player's fist through everything between the tracked hands and the hit: the recogniser, the button, the
// game's row of blows and the look along the fist.
#pragma once

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_punches.h"
#else
#include <array>
#include <cstddef>
#include <vector>

struct RecordedPunch {
    std::size_t side;  // 0 left, 1 right
    enum { Missed, Landed, Ignored } then;
    int start;         // milliseconds, when the fist left
    // Milliseconds; the head, in millimetres from its first place, its turn to the right and up in tenths of a degree; the
    // left hand, the right hand; whether each was closed.
    std::vector<std::array<short, 14>> poses;
};
#endif

#include <cstring>
#include <numbers>
#include <string>

#include "blow_game.h"
#include "xr/fist_strike.h"

namespace {

constexpr float kEyes = 1.6f;  // metres above the feet

struct Trial {
    float turned = 0;      // degrees to the right: how far from its own way the stroke goes
    int rate = 72, updates = 60, phase = 0;
    float runs = 0;        // metres a second: the enemy leaves, across the stroke, as soon as the fist has touched him
    bool stick = false;    // the left stick is pushed, from a run
    bool gaps = true;      // the game says how far the enemy is
    bool listed = true;    // and whether one is in reach
    bool along = true;     // the detour of the sphere is there
    bool beside = false;   // the enemy stands beside the first part of the stroke, and the fist goes past him
    bool known = true;     // the game's list says where each enemy is
    bool other = false;    // the other hand does what it did that night, instead of resting where it was
    const std::vector<Game::Part>* body = nullptr;  // of an enemy who stands at `foe` and stays there
    core::Vec3 foe{};
    // The player goes ahead at this pace while the stick is pushed, and the enemy stands where his fist would be at him `meets`
    // milliseconds after it has left, were nothing to slow him down. In the game a stick at rest and a blow both stop him. How
    // soon is not known: at once, or by a third in this many seconds.
    float pace = 0, stops = 0;
    int meets = 0;
    int late = 0;          // milliseconds from the button to the beginning of the blow
    int lags = 0;          // and for which the game still sees a stick that has been let go
    bool lends = false;    // the fist has a blow with no move of the player
    bool refuses = false;  // or the mod says so, and it cannot be
    float farther = 0;     // metres that the enemy stands behind the end of the stroke
    float reach = 0;       // punch.reach_cm
};

struct Outcome {
    std::size_t punches = 0, hits = 0;
    std::optional<int> recognised, hit, touched;  // milliseconds after the fist left
    core::Vec3 push{}, way{};
    std::array<unsigned, 2> touches{};
    bool other_move = false;
    bool would = false;  // the fist would have met him, had nothing slowed the player down
    bool moved = false;  // the button went down for it, the stick was let go, or the game began an attack of its own
    std::string line;
    std::optional<Game::Landed> landed;
};

struct Sample {
    core::Pose eyes;
    std::array<core::Vec3, 2> hands;
    std::array<bool, 2> closed;
};

Sample At(const RecordedPunch& punch, float ms) {
    const auto& poses = punch.poses;
    std::size_t i = 0;
    while (i + 2 < poses.size() && poses[i + 1][0] <= ms) ++i;
    const auto &a = poses[i], &b = poses[i + 1];
    const float part = std::clamp((ms - a[0]) / static_cast<float>(b[0] - a[0]), 0.f, 1.f);
    const auto in = [&](std::size_t k) { return a[k] + (b[k] - a[k]) * part; };
    const auto place = [&](std::size_t k) { return core::Vec3{in(k), in(k + 1), in(k + 2)} * .001f; };
    constexpr float kHalf = std::numbers::pi_v<float> / 3600;
    const float yaw = -in(4) * kHalf, pitch = in(5) * kHalf;
    const core::Quat turn = core::Multiply({0, std::sin(yaw), 0, std::cos(yaw)}, {std::sin(pitch), 0, 0, std::cos(pitch)});
    return {{turn, place(1)}, {place(6), place(9)}, {part < .5f ? a[12] != 0 : b[12] != 0, part < .5f ? a[13] != 0 : b[13] != 0}};
}

core::Vec3 InModel(core::Vec3 room) { return {room.x, -room.z, room.y + kEyes}; }

Outcome Throw(const RecordedPunch& punch, const Trial& trial) {
    constexpr std::uint64_t kStart = 9'000'000;
    const auto start = static_cast<float>(punch.start);
    const core::Vec3 left_from = At(punch, start).hands[punch.side];
    const float turn = trial.turned * std::numbers::pi_v<float> / 180;
    const auto fist = [&](float ms) {
        const auto d = At(punch, ms).hands[punch.side] - left_from;
        return left_from + core::Vec3{d.x * std::cos(turn) - d.z * std::sin(turn), d.y, d.x * std::sin(turn) + d.z * std::cos(turn)};
    };
    // He stands so that the fist would go some 25 cm into him at the end of the arm.
    core::Vec3 far{};
    for (float ms = start; ms < start + 400; ms += 10) {
        const auto d = InModel(fist(ms)) - InModel(left_from);
        if (std::hypot(d.x, d.y) > std::hypot(far.x, far.y)) far = d;
    }
    far.z = 0;
    const auto way = far * (1 / core::Length(far));
    Game game;
    game.along = trial.along;
    game.tall = .6f;
    game.next = .45f;
    game.body = {{1234.5, -987.25, 55.5}, {std::cos(.7f), std::sin(.7f), 0}, {-std::sin(.7f), std::cos(.7f), 0}, {0, 0, 1}};
    const auto from = InModel(left_from);
    game.foe = core::Vec3{from.x, from.y, 1.1f} + far + way * (.20f + trial.farther);
    if (trial.beside) game.foe = core::Vec3{from.x, from.y, 1.1f} + way * .20f + core::Vec3{-way.y, way.x, 0} * (punch.side ? -.35f : .35f);
    if (trial.body) game.parts = *trial.body, game.foe = trial.foe;
    const auto stood = game.body.position;
    float gone = 0, speed = trial.pace;  // metres ahead since the first pose, and metres a second
    float freely = 0;                    // and how far he would be, had nothing slowed him down
    if (trial.pace > 0) {
        const auto then = InModel(fist(start + static_cast<float>(trial.meets)));
        game.foe = core::Vec3{then.x, then.y, 1.1f} + way * .20f + core::Vec3{0, trial.pace * (start + static_cast<float>(trial.meets)) / 1000, 0};
    }
    const auto foe_stood = game.foe;
    std::uint64_t begins = 0, pushed = kStart;  // the last time the stick was pushed
    const std::atomic<double> lend{trial.lends ? 2. : 0.}, reach{trial.reach};
    ds2::FistBlows blows;
    blows.HearLend(&lend);
    blows.HearReach(&reach);
    core::PunchMotion motion;
    xr::FistStrike strike;
    core::PadKeys keys;
    Outcome out;
    out.way = way;
    std::string line;
    std::uint64_t now = 0, free = 0, busy_until = 0;
    std::array<core::Vec3, 2> hands{};
    bool stick = trial.stick, seen = false;
    const auto ask = [&](const std::string& request) {
        const auto order = core::ParseFists(request);
        auto report = blows.Answer(now, order->striking, line);
        if (!line.empty()) out.line = line;
        if (!trial.gaps) report.gaps = {};
        if (!trial.listed) report.reachable.reset();
        if (order->striking) {
            Check(*order->striking == punch.side, "the hand that strikes is the one that is named");
            ++out.punches;
            if (!out.recognised) out.recognised = static_cast<int>(now - kStart) - punch.start;
        }
        return core::FistReply(report);
    };
    int poses = 0, updates = 0;
    const auto end = static_cast<std::uint64_t>(punch.poses.back()[0]);
    for (std::uint64_t ms = 0; ms < end + 500; ++ms) {
        now = kStart + ms;
        const float at = static_cast<float>(std::min(ms, end));
        if (ms * trial.rate / 1000 >= static_cast<std::uint64_t>(poses)) {
            ++poses;
            const auto sample = At(punch, at);
            const auto rest = At(punch, trial.other ? at : 0);
            hands[punch.side] = InModel(fist(at));
            hands[1 - punch.side] = InModel(rest.hands[1 - punch.side]);
            core::GripSample grips{now};
            for (std::size_t side = 0; side < 2; ++side) {
                grips.curls[side] = {1, (side == punch.side ? sample : rest).closed[side] ? .9f : 0.f, 0};
                grips.grips[side] = core::Pose{{}, {hands[side].x, hands[side].z - kEyes, -hands[side].y}};
            }
            const bool punched = strike.Strike(ask, now, sample.eyes, grips, motion, true);  // as on a walk, which refuses more
            keys = {};
            keys.left_trigger = keys.right_trigger = 255;
            const bool bare = !game.blow && now >= busy_until && free && now - free >= 40;
            if (strike.Apply(now, punched, bare, false, keys)) keys.buttons |= core::kPadB;
            stick = trial.stick && !strike.Holds(now);
            out.moved |= strike.Holds(now) || (keys.buttons & core::kPadB);
            if (keys.left_trigger) free = 0;
            else if (!free) free = now;
        }
        if (stick) pushed = now;
        const bool still_pushed = trial.stick && now - pushed <= static_cast<std::uint64_t>(trial.lags);
        if (trial.pace > 0) {
            const float wants = stick && !game.blow && !begins && now >= busy_until ? trial.pace : 0;
            speed = trial.stops > 0 ? wants + (speed - wants) * std::exp(-.001f / trial.stops) : wants;
            const auto walk = [&](float& way_ahead, float metres) {  // two bodies do not go into each other
                const auto next = foe_stood - core::Vec3{0, way_ahead + metres, 0};
                if (std::hypot(next.x, next.y) >= .60f || next.y < 0) way_ahead += metres;
            };
            walk(gone, speed * .001f);
            walk(freely, trial.pace * .001f);
            game.foe = foe_stood - core::Vec3{0, gone, 0};
            const auto to = foe_stood - core::Vec3{0, freely, 0} - InModel(fist(at));
            out.would |= at >= start && at < start + 350 && std::hypot(to.x, to.y) <= .30f;
            for (std::size_t i = 0; i < 3; ++i) game.body.position[i] = stood[i] + (i == 0 ? game.body.forward.x : i == 1 ? game.body.forward.y : game.body.forward.z) * gone;
        }
        const float apart = std::hypot(hands[punch.side].x - game.foe.x, hands[punch.side].y - game.foe.y);
        if (apart <= .45f && at >= start && !out.touched) out.touched = static_cast<int>(ms) - punch.start;
        seen |= apart <= .38f && at >= start;
        if (seen) game.foe = game.foe + core::Vec3{-way.y, way.x, 0} * (trial.runs / 1000);
        if ((ms + trial.phase) * trial.updates / 1000 < static_cast<std::uint64_t>(updates)) continue;
        ++updates;
        const bool fresh = !std::exchange(game.button, (keys.buttons & core::kPadB) != 0) && game.button;
        if (!game.blow && fresh && still_pushed) {
            out.other_move = true;  // 0x10A7FE0: from a run the button swings an arm at whoever is ahead, for a second
            busy_until = now + 1000;
        } else if (!game.blow && fresh && now >= busy_until && trial.late) {
            if (!begins) begins = now + static_cast<std::uint64_t>(trial.late);
        } else if (!game.blow && (begins ? now >= begins : fresh && now >= busy_until)) {
            begins = 0;
            game.Begin();
            game.began.push_back(now);
        } else {
            if (!trial.refuses) game.Lend(blows, now);
            else if (!game.blow && blows.Lends(now)) blows.Refuse(now);
            game.Frame(&blows, now, 1.f / trial.updates);
        }
        out.moved |= game.blow;
        // The posed hands, and the joints at the wrists.
        for (std::size_t side = 0; side < 2; ++side) game.Pose(side ? 40 : 20, hands[side] - core::Vec3{0, .08f, 0});
        ds2::FistBlows::Hands felt{now, game.player.at(), {hands[0], hands[1]}, 1, core::InPunchingReach(game.foe, {hands[0], hands[1]}), {}, game.body};
        for (std::size_t side = 0; side < 2; ++side) felt.gaps[side] = core::FistGap(game.foe, hands[side]);
        const auto foe = game.body.right * game.foe.x + game.body.forward * game.foe.y;
        const auto& stands = game.body.position;
        felt.enemies.count = trial.known;
        felt.enemies.who[0] = kFoe;
        felt.enemies.at[0] = {stands[0] + foe.x, stands[1] + foe.y, stands[2]};
        blows.Feel(felt);
    }
    out.hits = game.hits.size();
    if (out.hits) {
        out.hit = static_cast<int>(game.hits.front() - kStart) - punch.start;
        out.push = game.body.Direction(game.pushes.front());
        out.landed = game.landed;
    }
    blows.Answer(now + 2000, {}, line);
    if (!line.empty()) out.line = line;
    out.touches = blows.Answer(now + 2000, {}, line).touches;
    return out;
}

}  // namespace
