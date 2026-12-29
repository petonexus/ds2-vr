#include "body_fixture.h"
#include "xr/convert.h"

namespace {

void RecenterCancelsTheCrouchPress() {
    Game game;
    game.crouched = false;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.right.grip = {true, true, {{}, {.2f, 1.2f, -.5f}}};
    controllers.input.right.active = true;
    std::uint64_t at = 1000, epoch = 0;
    float height = 1.7f;
    std::string why;
    Check(feed.Begin(at, 600000, why, true), "take the body in first person");
    const auto frames = [&](int count) {
        int presses = 0;
        while (count--) {
            auto frame = Frame(at += 10);
            frame.view_epoch = epoch;
            for (auto& view : frame.views) view.pose.position.y = height;
            feed.Send(frame, controllers);
            presses += (Buttons(game) & core::kPadRightShoulder) != 0;
        }
        return presses;
    };
    Check(frames(60) == 0, "wait in first person");
    height = 1.3f;
    Check(frames(2) > 0, "the physical crouch sent a press");
    game.crouched = true;
    ++epoch;
    Check(frames(220) == 0, "new tracking origin cancels the old crouch press and never toggles native posture");
    ++epoch;
    Check(frames(22) == 0, "a second recenter cannot replay the crouch edge");
}

core::Pose ReadHead(const Game& game) {
    std::istringstream words(Sent(game, "head"));
    std::string skip;
    for (int i = 0; i < 5; ++i) words >> skip;
    core::Pose pose;
    auto& [q, p] = pose;
    Check(bool(words >> q.x >> q.y >> q.z >> q.w >> p.x >> p.y >> p.z), "the head lease carries a tracked pose");
    return pose;
}

core::Vec3 HandFromHead(const Game& game) {
    std::istringstream words(Sent(game, "arms"));
    std::string skip;
    for (int i = 0; i < 4; ++i) words >> skip;
    core::Vec3 head, hand;
    Check(bool(words >> head.x >> head.y >> head.z), "the arm lease carries the same frame's head");
    for (int i = 0; i < 4; ++i) words >> skip;
    Check(bool(words >> hand.x >> hand.y >> hand.z), "the arm lease carries the tracked left hand");
    hand.z -= core::Stance::kEyeSetback;
    return hand - head;
}

void OneCommandUsesOneSampleForTheWholePosture(std::string_view only = {}) {
    using enum core::CalibrationPosture;
    Game game;
    game.first_person = true;
    xr::ControllerFrame controllers;
    controllers.focused = controllers.input.left.active = controllers.input.right.active = true;
    xr::BodyFeed feed(game.Ask());
    std::uint64_t at = 1000, epoch = 2, origin = 2, serial = 0, request_id = 0;
    std::optional<core::RecenterRequest> request;
    std::string why;
    bool flat = false;  // a menu or a loading screen
    Check(feed.Begin(at, 6000, why, true), "take recenter fixtures");
    const auto step = [&](core::CalibrationPosture mode, float y, float yaw,
                          std::optional<core::CalibrationPosture> click = {}, bool hands = true,
                          int delta = 16, int serial_step = 1, bool focused = true, bool check_sent = true) {
        auto frame = Frame(at += delta, yaw);
        frame.view_epoch = epoch;
        frame.view_serial = (serial += serial_step);
        frame.reference_epoch = origin;
        controllers.focused = focused;
        const auto q = xr::ToCore(frame.views[0].pose).orientation;
        const auto centre = core::Vec3{.11f, y, .07f};
        for (std::size_t eye = 0; eye < frame.views.size(); ++eye) {
            auto& view = frame.views[eye];
            const auto p = centre + core::Rotate(q, {eye ? .032f : -.032f, 0, 0});
            view.pose.position = {p.x, p.y, p.z};
        }
        controllers.pose.left.grip = {true, hands, {q, centre + core::Rotate(q, {-.21f, -.32f, -.27f})}};
        controllers.pose.right.grip = {true, true, {q, centre + core::Rotate(q, {.22f, -.31f, -.3f})}};
        if (click) request = core::RecenterRequest{++request_id, *click};
        const auto result = feed.Calibrate(frame, controllers, mode, request);
        const bool sent = feed.Send(frame, controllers);
        if (flat) check_sent = false;
        if (check_sent && focused && delta >= 0 && serial_step > 0) Check(sent, "send the same frame to the three leases");
        if (!result) return std::optional<bool>{};
        Check(request && result->id == request->id, "only the active click can complete");
        request.reset();
        return std::optional(result->applied);
    };
    const auto neutral = [&] {
        const auto head = ReadHead(game);
        Check(core::Length(head.position) < .001f &&
              core::Length(core::Rotate(head.orientation, {0, 0, -1}) - core::Vec3{0, 0, -1}) < .001f,
              "the same valid sample calibrates position, elevation and horizontal heading");
        Check(core::Length(HandFromHead(game) - core::Vec3{-.21f, -.32f, -.27f}) < .002f,
              "the left hand kept its physical relation to the same head sample");
    };
    for (int i = 0; i < 10; ++i) step(Walking, 1.70f, 0);
    if (only == "loading") {
        flat = true;
        feed.OnMenu(core::MenuStick::Other);
        step(Unknown, 1.70f, .33f);
        const auto before = feed.calibration_revision();
        Check(step(Unknown, 1.74f, .33f, Unknown, false) == true && feed.calibration_revision() == before + 1,
              "the panel's button counts on a loading screen, with no hand in sight and no body yet");
        for (int i = 0; i < 5; ++i) Check(!step(Unknown, 1.70f, 0), "once");
        flat = false;
        feed.OnMenu(core::MenuStick::Analog);
        for (int i = 0; i < 3; ++i) step(Walking, 1.74f, .33f);
        neutral();
        Check(feed.calibration_revision() == before + 1, "and the world that comes keeps that centre");
        Check(feed.centred_off_world() == 1, "the flat screen moves for that click");
        step(Truck, 1.18f, 0);
        step(Truck, 1.18f, 0, Truck);
        step(Walking, 1.74f, .33f);
        step(Walking, 1.74f, .33f);
        Check(feed.calibration_revision() > before + 1 && feed.centred_off_world() == 1, "and for no change of posture in the world");
        return;
    }
    if (only == "unchanged") {
        const auto before = feed.calibration_revision();
        Check(step(Walking, 1.70f, 0, Walking) == true && feed.calibration_revision() == before,
              "an explicit reference equal to the default does not disturb the input streams");
        ++epoch;
        step(Walking, 1.85f, .3f, {}, true, 5100);
        Check(std::abs(ReadHead(game).position.y - .15f) < .001f,
              "explicitly confirming the default still preserves it after a long focus interruption");
        return;
    }
    Check(step(Walking, 1.81f, .70710678f, Walking) == true, "accept one walking recenter");
    neutral();
    const auto revision = feed.calibration_revision();
    if (only == "equal tick") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "a queued capture must not report success before either reference changes");
        Check(feed.calibration_revision() == revision && std::abs(ReadHead(game).position.y - .03f) < .001f,
              "the second head sample cannot change bases ahead of the arm lease");
        Check(step(Walking, 1.89f, .33f) == true, "the next eligible arm tick reports that the reference is applied");
        Check(feed.calibration_revision() == revision + 1 && std::abs(ReadHead(game).position.y - .05f) < .001f,
              "the captured sample, rather than the later arm tick, supplies the new height");
        return;
    }
    if (only == "queued loss") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "capture the new XR sample at the shared tick without confirming it");
        Check(step(Walking, 1.84f, .33f, {}, false) == false, "losing a grip must report cancellation of the accepted capture");
        step(Walking, 1.81f, .70710678f);
        Check(feed.calibration_revision() == revision, "loss before the arm tick cancels the pending capture");
        neutral();
        return;
    }
    if (only == "queued expiry") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "wait for an arm tick after capture");
        Check(step(Walking, 1.81f, .70710678f, {}, true, 160) == false, "an expired capture reports cancellation");
        Check(feed.calibration_revision() == revision, "a capture older than the input lease cannot change the reference");
        neutral();
        return;
    }
    if (only == "queued focus" || only == "queued transition" || only == "queued duplicate loss") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "defer the click without confirming it");
        if (only == "queued focus") {
            Check(step(Walking, 1.84f, .33f, {}, true, 16, 1, false) == false, "focus loss cancels the pending click");
            ++epoch;
        } else if (only == "queued transition") {
            Check(step(Truck, 1.2f, .19f) == false, "a different posture cancels the pending click");
        } else {
            Check(step(Walking, 1.84f, .33f, {}, false, 0, 0) == false, "loss on a repeated view cancels the pending click");
        }
        Check(!step(Walking, 1.81f, .70710678f), "the canceled click does not replay");
        Check(feed.calibration_revision() == revision, "cancellation preserves the walking reference");
        neutral();
        return;
    }
    if (only == "queued close" || only == "queued rejected") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "defer the old click");
        if (only == "queued close") request.reset();
        else Check(step(Walking, 1.81f, .70710678f, Board, true, 0) == false, "reject only the new incompatible click");
        Check(!step(Walking, 1.81f, .70710678f), "a closed or superseded click has no completion");
        Check(feed.calibration_revision() == revision, "a canceled click cannot alter the reference");
        neutral();
        return;
    }
    if (only == "queued replacement") {
        Check(!step(Walking, 1.84f, .33f, Walking, true, 0), "defer first click");
        Check(!step(Walking, 1.92f, .33f, Walking, true, 0), "defer its replacement on the same tick");
        Check(step(Walking, 1.94f, .33f) == true, "complete only the newer click");
        Check(feed.calibration_revision() == revision + 1 && std::abs(ReadHead(game).position.y - .02f) < .001f,
              "the replacement capture sets the applied reference");
        return;
    }
    if (only == "duplicate") {
        Check(step(Walking, 1.94f, .14f, Walking, true, 16, 0) == false, "a repeated XR serial cannot recalibrate on a later tick");
        step(Walking, 1.81f, .70710678f);
        neutral();
        return;
    }
    if (only == "old epoch") {
        const auto room = feed.room_revision();
        --epoch;
        Check(step(Walking, 1.94f, .14f, Walking, true, 16, 1, true, false) == false,
              "an older view epoch is stale even with later serial and game tick");
        Check(feed.room_revision() == room, "an outdated frame cannot publish a different camera room");
        ++epoch;
        step(Walking, 1.81f, .70710678f);
        neutral();
        return;
    }
    if (only == "rewind") {
        Check(step(Walking, 1.94f, .14f, Walking, true, -4) == false, "a backwards clock cannot replace the reference");
        step(Walking, 1.81f, .70710678f);
        step(Walking, 1.81f, .70710678f);
        Check(feed.calibration_revision() == revision, "the rejected clock rollback preserves the active reference");
        neutral();
        return;
    }
    if (only == "tracking gap") {
        ++epoch;
        step(Walking, 1.81f, .70710678f);
        neutral();
        Check(Sent(game, "arms").find(" pause 3") != std::string::npos,
              "a new view epoch interrupts hand actions even when the physical reference is unchanged");
        return;
    }
    if (only == "focus") {
        Check(step(Walking, 1.94f, .14f, Walking, true, 16, 1, false) == false, "an unfocused click is declined");
        ++epoch;
        step(Walking, 1.62f, .61f, {}, true, 5100);
        step(Walking, 1.81f, .70710678f);
        neutral();
        return;
    }
    Check(step(Walking, 1.81f, .70710678f, Walking) == true && feed.calibration_revision() == revision,
          "a second recenter at the same posture does not add an offset");
    Check(step(Unknown, 1.18f, 0, Truck) == false && feed.calibration_revision() == revision,
          "an unconfirmed transition cannot change the saved calibration");
    Check(step(Truck, 1.18f, 0, Truck) == false, "first cab report still needs a matching second sample");
    Check(step(Truck, 1.18f, 0, Truck, false) == false && feed.calibration_revision() == revision,
          "loss of hands does not apply the request");
    step(Truck, 1.18f, 0);
    Check(step(Truck, 1.18f, 0, Truck) == true, "accept seat calibration on a stable frame");
    neutral();
    const auto cab_revision = feed.calibration_revision();
    Check(step(Truck, 1.21f, .22f, Walking) == false && feed.calibration_revision() == cab_revision,
          "a walking panel snapshot cannot recalibrate a confirmed cab");
    step(Truck, 1.28f, 0);
    Check(std::abs(ReadHead(game).position.y - .1f) < .001f, "natural movement still changes eye height after calibration");
    if (only == "return") {
        step(Walking, 1.81f, .38f, {}, false);
        step(Walking, 1.81f, .38f, {}, false);
        const auto head = ReadHead(game);
        const core::Quat wanted = core::Multiply(core::Quat{0, -.70710678f, 0, .70710678f},
                                                 core::Quat{0, .38f, 0, std::sqrt(1.f - .38f * .38f)});
        Check(std::abs(head.position.y) < .001f &&
              core::Length(core::Rotate(head.orientation, {0, 0, -1}) - core::Rotate(wanted, {0, 0, -1})) < .001f,
              "leaving the seat restores the walking origin even when the left grip is unavailable");
        Check(Sent(game, "arms").find(" lost ") != std::string::npos, "a missing hand is still reported lost");
        step(Walking, 1.81f, .38f);
        Check(core::Length(HandFromHead(game) - core::Rotate(wanted, {-.21f, -.32f, -.27f})) < .002f,
              "the recovered hand uses the walking heading without a second recenter");
        return;
    }
    step(Board, 1.52f, .38f);
    Check(step(Board, 1.52f, .38f, Board) == true, "the board owns another reference");
    neutral();
    step(Walking, 1.81f, .70710678f);
    step(Walking, 1.81f, .70710678f);
    neutral();
    step(Truck, 1.18f, 0);
    step(Truck, 1.18f, 0);
    neutral();
    ++epoch;
    ++origin;
    Check(step(Truck, 1.14f, .2f, Truck) == false, "runtime reference changes drop incompatible saved poses and cancel the request");
    step(Walking, 1.81f, .70710678f);
    step(Walking, 1.81f, .70710678f);
    Check(std::abs(ReadHead(game).position.y - .67f) < .001f, "never restore a walking reference from the previous XR space");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        OneCommandUsesOneSampleForTheWholePosture(argv[1]);
        return 0;
    }
    RecenterCancelsTheCrouchPress();
    OneCommandUsesOneSampleForTheWholePosture();
    for (const auto test : {"loading", "unchanged", "equal tick", "queued loss", "queued expiry", "queued focus", "queued transition",
                            "queued duplicate loss", "queued close", "queued rejected", "queued replacement", "duplicate",
                            "old epoch", "rewind", "tracking gap", "focus", "return"})
        OneCommandUsesOneSampleForTheWholePosture(test);
}
