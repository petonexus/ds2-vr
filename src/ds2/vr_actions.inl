// What he chose in the wheel, and what his hands feel of all that the mod shows. On the session's thread. Included after Output.

void VrSession::Output::MapControls(const VrPorts& ports) {
    const auto map = PlayerControls();
    // Remember available channels only, never a user's button presses. Bindings may appear over several frames.
    const int seen = xr::ControlInputs(controllers, map.profile == 1);
    if (seen >= 0 && (control_inputs < 0 || (control_inputs | seen) != control_inputs)) {
        control_inputs = control_inputs < 0 ? seen : control_inputs | seen;
        if (ports.log) ports.log("VR: controller inputs " + std::to_string(control_inputs));
    }
    xr::BindControls(controllers, map);  // the weapon, panel and game must see the same press
}

void VrSession::Output::Idle(bool may, const core::Pose& head, const xr::StereoFrame& frame, const VrPorts& ports) {
    const auto now = GetTickCount64();
    const auto marker = CompassFeedback(now);
    if (may) idle_ticks[1] = core::StrongerTick(idle_ticks[1], marker);
    const bool was = scope.looks_far();
    const bool free = may && body->hand_free(0) && body->hand_free(1) && core::Ideas::On(core::Idea::FarHands);
    const bool pushed = scope.HearPushes(free && xr::Tracked(frame, true), head, controllers, now);
    // No hand counts as empty here, so none opens it at the eyes.
    if (scope.LookFar(may && xr::Tracked(frame, true), head, {}, FarMarkOffer(scope.hint(), now), controllers, frame.display_time, now)) {
        body->PressAction(core::FarMark::kPress);
        NoteFarMark();
        if (ports.log) ports.log("look far: marks what is in the middle");
    }
    if (was != scope.looks_far() && ports.log) ports.log(was ? "look far: closed" : pushed ? "look far: by both hands" : "look far: from the wheel");

    const auto line = photo.Follow(now, [&](UINT64 list) { return gpu && gpu->finished(list); });
    if (!line.empty() && ports.log) ports.log(line);
    if (photo.TakeCount()) idle_ticks = {core::Tick{.25f, 20}, core::Tick{.25f, 20}};
    if (photo.TakeShutter()) idle_ticks = {core::Tick{.6f, 30, 90}, core::Tick{.6f, 30, 90}};
    if (auto thumb = photo.TakeSmall(); !thumb.empty()) {
        photo_card.Show(std::move(thumb));
        idle_ticks[0] = core::Tick{.4f, 25};  // the hand where it shows
    }
}

std::optional<unsigned> VrSession::Output::Observer(const core::Pose& head, bool world, std::uint64_t now) {
    const auto* bearing = VrSession::spotter_test;
    if (!bearing || !spotter.Sample(now, bearing->load(std::memory_order_relaxed),
            world && body && body->world_buttons() && body->head_taken() && controllers.focused)) return {};
    const auto view = RideHeading(head, *body, now);
    return view ? spotter.Direction(view->heading) : std::nullopt;
}

core::Tick VrSession::Output::PointAtGoal(bool allowed, const core::Pose& head, std::uint64_t now) {
    const auto& aim = controllers.pose.left.aim;
    const auto& hand = controllers.input.left;
    const auto offset = aim.pose.position - head.position;
    const bool pointing_now = allowed && core::Ideas::On(core::Idea::GoalPulse) && controllers.focused &&
        hand.active && !hand.squeeze_inactive && !hand.trigger_inactive && hand.lost_pressure <= .4f &&
        hand.squeeze >= 0 && hand.squeeze < .20f && hand.trigger >= 0 && hand.trigger < .20f &&
        aim.valid && aim.tracked && std::hypot(offset.x, offset.z) >= .40f && body->hand_free(0) &&
        !body->unstable() && !body->arms_open() && !body->magazines().pickup && !body->shows_interface() &&
        !RideCamera() && !CurrentBoardVisit();
    const auto* player = pointing_now ? RestPlayer(now) : nullptr;
    if (player != pointing_player || !player || now < pointing_read) {
        pointing_player = player;
        pointing = {};
        direction_tick = {};
        pointing_read = 0;
    }
    if (!player) return {};
    if (!pointing_read || now - pointing_read >= 250) {
        static const auto tables = decima::ResolveMissionOrderTables();
        pointing_read = now;
        pointing.mission = 0;
        if (tables) {
            const auto orders = decima::ReadMissionOrders(*tables, nullptr, &pointing.mission);
            if (orders.empty() || !orders.front().current || RestPlayer(now) != player) pointing.mission = 0;
        }
    }
    return direction_tick.Point(now, pointing.mission, pointing.Point(aim.pose, head, *body, now));
}

// For each hand the one that goes first.
xr::PerHand<core::Tick> VrSession::Output::TakeTicks() {
    auto ticks = body->TakeTicks();
    const auto eyes = scope.TakeTicks(), idle = std::exchange(idle_ticks, {});
    ticks.left = core::StrongerTick(ticks.left, core::StrongerTick(eyes[0], idle[0]));
    for (const auto& tick : {core::StrongerTick(eyes[1], idle[1]), panel->TakeTick(), gear.TakeTick(), cargo_view.TakeTick()})
        ticks.right = core::StrongerTick(ticks.right, tick);
    return ticks;
}

void VrSession::Output::Do(core::WheelAction action, const VrPorts& ports) {
    if (action == core::WheelAction::None) return;
    if (action == core::WheelAction::LookFar) scope.Choose();
    else if (action == core::WheelAction::Photo) photo.AskSoon(GetTickCount64());
    else body->PressAction(core::PressOf(action));
    if (ports.log) ports.log("wheel: action " + std::to_string(static_cast<unsigned>(action)));
}

void VrSession::Output::DoWheel(const VrPorts& ports) {
    if (gear.TakeCanteen()) {
        body->GiveCanteen();
        if (ports.log) ports.log("wheel: he has the canteen, for the mouth");
    }
    Do(gear.TakeAction(), ports);
    if (const auto* note = gear.TakeNote(); note && ports.log) ports.log(std::string("wheel: ") + note);
}

void VrSession::Output::PrepareRide(bool eligible, bool full) {
    may_enter = eligible;
    body->SetBoardPiece(eligible && controllers.focused && !scope.shown() ? BoardPieceNow() : std::nullopt);
    const bool walking = eligible && !scope.shown() && !gear.open() && !cargo_view.list_shown() &&
                         body->shows_interface() && !body->sight() && CompassMarkOpen(GetTickCount64());
    body->SetCompassMark(walking ? &TapCompassMark : nullptr);
    body->SetRideVisor(full, RideCamera() || CurrentBoardVisit(),
                       full && may_enter && body->shows_interface() && !scope.shown() && RideMarkReady(GetTickCount64()));
    const auto& left = controllers.input.left;
    NoteEntryPress(controllers.focused && left.active && !left.primary_inactive && left.primary);
}

// Before the game sees the press that gets on, by the button or by a hand that closes on the way in: what is offered then names the
// vehicle whose cut-in stays out.
void VrSession::Output::NoteEntryPress(bool down) {
    if (!down || std::exchange(entry_pressed, down) || !may_enter) {
        entry_pressed = down;
        return;
    }
    const auto tick = GetTickCount64();
    const auto* player = RestPlayer(tick);
    if (!player || !rides) return;
    const auto selected = decima::ReadRideOffer(reinterpret_cast<std::uintptr_t>(player), *rides);
    if (const auto target = ride.CutInTarget(player, tick, selected)) NoteBoardEntryPress(player, target, tick);
}
