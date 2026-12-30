// Included after VrSession::Output. Keep the last layer for the highest-priority active use.
void VrSession::Output::PlaceScreen(const xr::StereoFrame& frame, const EyeLens& lens) {
    const bool tracked = xr::Tracked(frame, true);
    const auto space = frame.ReferenceEpoch() + body->centred_off_world();
    const auto previous = reading;
    if (!picture || !picture->flat || picture->halves || exploring || !SceneIsClear()) reading = FullScene::No;
    else if (reading == FullScene::No) reading = SceneReading();
    const bool read = reading != FullScene::No, opened = read && previous == FullScene::No;
    // Keep the front of the surrounding scene and the old window. Both the stereo window and a choice use quads,
    // so switching between them does not by itself move the screen to where the player can now read it.
    if (screen.Moves(shown.changed && shown.flat && !read, tracked, space))
        plane.pose = xr::ToXr(core::ScreenBefore(xr::ToEyes(frame.views), core::kScreenAway));
    if (!read || opened) quad = plane;
    if (read && read_screen.Moves(opened, tracked, space)) {
        const auto at = core::ChoiceScreen(xr::ToEyes(frame.views), lens.fields, plane.width / plane.height);
        quad = {xr::ToXr(at.pose), at.width, at.height};
    }
}

// For the mod's own frames: the head that a picture names, if it was tracked.
std::optional<OwnFrames::Head> VrSession::Output::HeadOf(const render::RingPicture& next) const {
    const auto head = std::ranges::find(sent, next.head.serial, &Sent::serial);
    if (!next.head.serial || head == sent.end() || !head->tracked || !next.head.Names(head->serial, head->lease)) return {};
    const OwnFrames::Head at{head->poses, head->fov, head->epoch, head->display, head->magazines, head->smooth_heading, head->grips, head->look, head->carries};
    return head->scoped ? Scope::Still(at) : at;
}

// After each frame of the headset: what it showed is held, and a game that gives nothing to make frames from is not held back.
void VrSession::Output::OwnSubmitted(const VrPorts& ports, XrTime display, XrDuration refresh) {
    own->Seen(picture.get(), display, refresh);
    own->Submitted(*gpu, picture, hud_pictures);
    const bool idle = own->idle();
    RestReflex(ReflexRests(idle, picture != nullptr, picture && picture->flat));
    if (idle == std::exchange(own_idle, idle)) return;
    GamePairClock().Start(!idle, false, !idle);
    if (ports.log) ports.log(idle ? "VR: nothing to make frames from, so the game draws at its own pace"
                                  : "VR: the mod makes the frames between two pairs again");
}

bool VrSession::Output::BoardViewReady(const render::RingPicture& next, BoardCameraReturn returning, std::uint64_t now) const {
    if (!picture || !picture->flat || next.flat || next.id <= picture->id || !next.head.serial ||
        !returning.returned || next.head.board.exit != returning.exit || !core::NearbyBoardViews(picture->head.board, next.head.board) ||
        !controllers.focused || sent.empty() || !body->head_taken()) return false;
    const auto matched = std::ranges::find(sent, next.head.serial, &Sent::serial);
    constexpr std::uint64_t kFreshPoseMs = 60;
    if (matched == sent.end() || !next.head.Names(matched->serial, matched->lease) ||
        matched->lease != sent.back().lease || matched->lease != ParseHeadId(body->head_lease()).value_or(0) ||
        !matched->tracked || !sent.back().tracked || matched->epoch != sent.back().epoch ||
        matched->tick <= returning.returned ||
        now < matched->tick || now - matched->tick > kFreshPoseMs || now - sent.back().tick > kFreshPoseMs) return false;
    const auto previous = xr::ToCore(sent.back().poses[0]), matched_pose = xr::ToCore(matched->poses[0]);
    const auto a = previous.orientation, b = matched_pose.orientation;
    constexpr float kCosHalfTwelveDegrees = .9945219f;
    return std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > kCosHalfTwelveDegrees &&
           core::Length(previous.position - matched_pose.position) <= 0.20f;
}

bool VrSession::Output::DrawHud(std::size_t part, ID3D12Resource* image, const xr::OverlayPixels& pixels) {
    std::string error;
    const auto& held = hud_pictures[part].picture;
    const auto* view = held ? hud_views.Of(held, *hud_blit, *gpu, error) : nullptr;
    bool recorded = false;
    if (!view || !gpu->TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = hud_blit->Record(list, *view, image, pixels.light, pixels.crop, error);
        }, error)) return false;
    hud_views.Drawn(view, gpu->submitted());
    return recorded;
}

// One overlay, or none when it has no picture or no light. With a `box`, only that part of the picture is shown, `width`
// metres across; without one, the whole picture is.
void VrSession::Output::ShowPart(std::size_t part, const render::RegionNewest& newest, float light, const core::Pose& pose, float width,
              const core::PixelRect& box, int place) {
    hud_pictures[part] = newest;
    auto& overlay = overlays[place < 0 ? part : place];
    overlay.draw = nullptr;
    overlay.shown = {};
    overlay.speck = {};
    overlay.as_sent = false;
    if (light <= 0 || width <= 0 || !LayPart(overlay, newest, light, pose, width, box)) return;
    overlay.draw = [this, part, &overlay](ID3D12Resource* image) { return DrawHud(part, image, overlay.pixels); };
}

static std::optional<render::Interaction> InteractionFor(decima::RideAction action) {
    using enum decima::RideAction;
    switch (action) {
    case Truck: return render::Interaction::Truck;
    case Motorcycle: return render::Interaction::Motorcycle;
    case Terminal: return render::Interaction::Terminal;
    case TerminalTap: return render::Interaction::TerminalTap;
    case Construction: return render::Interaction::Construction;
    case ConstructionTap: return render::Interaction::ConstructionTap;
    case LadderTap: return render::Interaction::LadderTap;
    default: return {};
    }
}

// What a hand that reaches out and closes may do. The two that the game wants held are those of RideHint.
static core::UseOffer UseOfferOf(decima::RideAction action) {
    using enum decima::RideAction;
    switch (action) {
    case Terminal: case Construction: return core::UseOffer::Hold;
    case Truck: case Motorcycle: case TerminalTap: case ConstructionTap: case LadderTap: return core::UseOffer::Tap;
    default: return core::UseOffer::None;
    }
}

// Both sticks held take the parked vehicle beside him apart, so the camera stays for it and the hands feel the count.
void VrSession::Output::OfferApart(bool world, std::uint64_t now) {
    const auto offer = apart.Follow(world && rides ? RestPlayer(now) : nullptr, now, [&](const void* player) {
        return decima::ReadTakeApart(reinterpret_cast<std::uintptr_t>(player), *rides);
    });
    body->SetTakeApart(!offer ? core::HoldOffer::None : offer->allowed ? core::HoldOffer::Open : core::HoldOffer::Refused,
                       offer ? std::optional(offer->share) : std::nullopt);
    if (body->apart_refused()) apart_refused_at = now;
}

void VrSession::Output::PlaceEntry(bool eligible, bool line_visible, bool offered, bool speech, const core::EyePair& eyes,
                                   const core::Fit& fit, std::uint64_t now) {
    const auto& left = controllers.input.left;
    const bool available = eligible && rides && panel_picture && !left.menu && !left.primary_inactive;
    const auto action = ride.Follow(available ? RestPlayer(now) : nullptr, now, offered, [&](const void* player) {
        return decima::ReadRideOffer(reinterpret_cast<std::uintptr_t>(player), *rides);
    }, left.primary || body->uses_offer(), LastForcedView(now).prompts > 0);
    body->SetUseOffer(UseOfferOf(ride.offered()), ride.truck_target());
    const auto& right = controllers.input.right;
    const bool controls = line_visible && panel_picture && right.active && !right.primary_inactive && !right.secondary_inactive;
    static const auto zipline = decima::ResolveZiplineTables();
    const auto* actor = controls && zipline && !AnotherCamera() ? PlayerEntity() : nullptr;
    auto choice = line_hint.Follow(actor, now, right.primary || right.secondary, [&](const void* player) {
        return decima::ReadZipline(reinterpret_cast<std::uintptr_t>(player), *zipline);
    });
    entry_line = !offered ? choice : std::nullopt;
    const auto distance = fit.Get(core::FitKey::SubtitleDistance);
    auto kind = InteractionFor(action);
    if (!kind && !entry_line && !offered && !speech && ride.cargo_denied()) kind = render::Interaction::CargoDoesNotFit;
    // He holds both sticks beside a vehicle with cargo on it: say why nothing happens, and a moment longer.
    if (!entry_line && apart_refused_at && now - apart_refused_at < 1500) kind = render::Interaction::VehicleLoaded;
    if (!entry_line && !kind && body->canteen_dry(now)) kind = render::Interaction::CanteenEmpty;
    static const auto ropes = decima::ResolveRopeTables();
    const bool on_rope = line_visible && panel_picture && ropes && left.active && !left.menu && !left.primary_inactive && !AnotherCamera();
    const bool lets_go = rope_hint.Follow(on_rope ? PlayerEntity() : nullptr, now, offered, LastForcedView(now).prompts > 0,
                                          left.primary, [&](const void* player) {
        return decima::RopeLetsGo(reinterpret_cast<std::uintptr_t>(player), *ropes);
    });
    if (!kind && !entry_line && lets_go) kind = render::Interaction::RopeRelease;
    constexpr float kHeight = render::kInteractionWidth * render::kRideHeight / render::kRideWidth;
    const auto pose = entry_place.Follow(eyes, now, kind || entry_line, distance, fit.Get(core::FitKey::SubtitleBelow), kHeight, speech);
    entry.reset();
    if ((kind || entry_line) && pose) {
        if (kind) entry_kind = *kind;
        const float scale = distance / core::SubtitlePlace::kDistance;
        entry = core::PanelPlane{*pose, render::kInteractionWidth * scale, kHeight * scale};
    }
}

// A tip of the tutorial, on the game's flat screen for the map and else in the world. All that asks for something now, or that he looks
// at, goes before it, and it waits meanwhile.
void VrSession::Output::OfferTip(bool may, const core::EyePair& eyes, const core::Fit& fit, std::uint64_t now, const VrPorts& ports) {
    const auto has = body->taken();
    const bool flat = has && has->what == core::Taken::Map;
    const bool room = panel_picture && picture && picture->flat == flat && may && !entry && !project_label && !edge_light &&
                      !lean_light.side() && !prompts.shown() && !cargo_view.list_shown() && !cargo_view.label() && !wrist_screen &&
                      !gear.open() && !scope.shown() && !photo.left(now) && !body->sight() && !like_sign.plane;
    auto deeds = body->TakeDeeds();
    if (cargo_view.label()) deeds.doing |= core::LessonBit(core::Taken::Cargo, "BoxFace");
    const auto worked = tip.learning.Follow(deeds, now);
    const auto day = core::Today();
    auto memory = fit.tips();
    if (memory.Note(worked, day)) panel->NoteTips(memory);
    tip.shown = tip.tutorial.Follow(has, room && !tip.wheel.card(), worked, static_cast<core::TipsWhen>(fit.Get(core::FitKey::TipsWhen)), memory, day, now);
    if (!tip.shown && !tip.wheel.card()) return tip.place.Restart();
    if (tip.shown && std::exchange(tip.said, tip.shown) != tip.shown && ports.log) ports.log("tip: " + std::string(tip.shown->art));
    constexpr auto aspect = static_cast<float>(render::kTipWidth) / render::kTipHeight;
    const bool compact = fit.Get(core::FitKey::Tips) < 2;
    tip.plane = flat ? core::TipOn({xr::ToCore(plane.pose), plane.width, plane.height}, compact, aspect) : tip.place.Follow(eyes, compact, aspect, now);
}

void VrSession::Output::ClearWrist(std::uint64_t now, bool keep_monitor) {
    wrist_facing.Drop();
    wrist_look = false;
    wrist_screen.reset();
    monitor_pose.reset();
    reader.Follow(false, {}, {}, now);
    if (!keep_monitor) vitals = {};  // an always-shown monitor keeps its read cadence and glow through a gun action
    goal = {};
    cargo = {};
    cargo_player = nullptr;
    wrist_orders.clear();
    main_order.reset();
    order_player = nullptr;
    order_pages = {};
    if (!keep_monitor) condition_at = 0;
}

void VrSession::Output::RefreshOrders(const void* player, std::uint64_t now) {
    if (player != order_player || (player && (now < order_at || now - order_at >= 250))) {
        static const auto tables = decima::ResolveMissionOrderTables();
        decima::MissionStep step{tables ? decima::StepState::Off : decima::StepState::Tables};
        goal_sign.mission = 0;
        wrist_orders = player && tables ? decima::ReadMissionOrders(*tables, &step, &goal_sign.mission) : std::vector<core::WristOrder>{};
        if (player) LastStep().Note(step, now);
        if (player && RestPlayer(GetTickCount64()) != player) {
            wrist_orders.clear();
            player = nullptr;
        }
        // Only the first is shown: the mission of the menu's own line leads the list. The others stay in the game's menu.
        main_order.reset();
        if (!wrist_orders.empty()) main_order = std::move(wrist_orders.front());
        wrist_orders.clear();
        order_player = player;
        order_at = now;
    }
    order_pages.Follow(wrist_orders.size(), 0);
}

void VrSession::Output::ReadWristPages(bool watch, const core::Pose& head, std::uint64_t tick, WristTrace& trace) {
    const bool ready = watch && wrist_look && !gear.owns_stick();
    if (ready) {
        const auto now = GetTickCount64();
        RefreshOrders(RestPlayer(now), now);
    }
    pages_input.Follow(ready, order_pages.Previous(), order_pages.Next(wrist_orders.size()), head, controllers, tick);
    if (pages_input.page() == core::WristPage::None) return;
    order_pages.Follow(wrist_orders.size(), static_cast<int>(pages_input.page()));
    trace.Page();
}

bool VrSession::Output::PrepareWrist(bool world, bool tracked, const core::Pose& head, std::uint64_t now) {
    const auto& grip = controllers.pose.left.grip;
    // While the wheel of items is open the buttons are its own: a hand that closes on an item fires no gun.
    const bool gun_action = !gear.owns_stick() && xr::WristGunPriority(body->gun_requests(), xr::GunButtons(controllers), !!body->magazines().pickup);
    const auto rules = xr::WristMayShow(gun_action, LeftHandOnGun(), !!body->magazines().pickup, body->left_at_edge() && !gear.owns_stick());
    monitor_pose.reset();
    always_pose.reset();
    const bool hand_tracked = tracked && controllers.focused && controllers.input.left.active && grip.valid && grip.tracked;
    // The monitor turns with the viewer's up whichever way the forearm lies.
    const auto pose = hand_tracked ? monitor_roll.Follow(core::WristPanel(grip.pose), core::Rotate(head.orientation, {0, 1, 0}), now)
                                   : core::Pose{};
    // Always shown: no gaze, no gun action, no ride rule; only the back of the hand not turned away from the eyes, and no gun or
    // magazine in it. The hand and the head still have to be tracked in the world.
    if (world && hand_tracked && rules.always && PlayerFit().On(core::FitKey::WristAlways) && always_facing.Follow(head.position, pose, 75, 85, .2f))
        always_pose = pose;
    else always_facing.Drop();
    if (!world || !hand_tracked || !rules.look) {
        wrist_block = !world ? WristBlock::Context : !hand_tracked ? WristBlock::Tracking : WristBlock::Action;
        wrist_facing.Drop();
        wrist_look = false;
        return false;
    }
    const bool opens = !body->left_hand_full(), waits = !opens && !wrist_facing.shown();
    const bool within_reading_angle = wrist_facing.Hold(head.position, pose, now, opens);
    const bool facing = within_reading_angle && (gear.owns_stick() ? RestPlayerLately(now) : RestPlayer(now));
    wrist_block = facing ? WristBlock::Count : within_reading_angle ? WristBlock::Actor : waits ? WristBlock::Action : WristBlock::Pose;
    if (!facing) wrist_facing.Drop();
    wrist_look = facing && wrist_facing.Looked(head, pose, now, core::Ideas::On(core::Idea::Raised));
    if (facing) monitor_pose = pose;
    return facing;
}

void VrSession::Output::PlaceMonitor(const void* player, std::uint64_t now, WristTrace& trace) {
    auto& overlay = overlays[2];
    overlay.draw = nullptr;
    overlay.shown = {};
    monitor_ready = false;
    const auto lay = [this, &overlay](const core::Pose& at, std::uint32_t wide, std::uint32_t high) {
        constexpr float width = .08f;  // about the width of the back of the hand
        overlay.image_width = render::kPanelWidth;
        overlay.image_height = render::kPanelHeight;
        overlay.width = wide;
        overlay.height = high;
        overlay.plane = {xr::ToXr(at), width, width * static_cast<float>(high) / static_cast<float>(wide)};
        overlay.pixels = {monitor->picture(), {0, 0, wide, high}, 1};
        overlay.draw = [this](ID3D12Resource* image) {
            std::string error;
            bool recorded = false;
            const bool ran = gpu->TryOverlay([&](ID3D12GraphicsCommandList* list) {
                recorded = monitor_picture->Record(list, monitor->draw_data(), image, error);
            }, error);
            return ran && recorded;
        };
    };
    // Always shown, it also follows the player through rides and gun actions; the equipment wheel and another camera take it.
    const void* always_actor = always_pose && !AnotherCamera() && !gear.open() ? PlayerEntity() : nullptr;
    const auto& place = always_actor ? always_pose : monitor_pose;
    if (always_actor) wrist_block = monitor_picture ? WristBlock::Count : WristBlock::Resource;
    else if (monitor_pose && !player) wrist_block = WristBlock::Actor;
    else if (monitor_pose && gear.open()) wrist_block = WristBlock::Equipment;
    else if (monitor_pose && !monitor_picture) wrist_block = WristBlock::Resource;
    const bool visible = wrist_block == WristBlock::Count && place && monitor_picture;
    const auto before = levels.condition;
    levels = vitals.Follow(now, visible ? (always_actor ? always_actor : player) : nullptr, [&trace](const void* actor) {
        const auto started = QpcTicks();
        const auto sample = PlayerVitals(actor);
        const auto elapsed = QpcTicks() - started, frequency = QpcFrequency();
        if (started > 0 && elapsed >= 0 && frequency > 0) trace.ReadCost(static_cast<std::uint64_t>(elapsed * 1.0e6 / frequency));
        return sample ? sample->Levels() : core::Vitals{};
    });
    if (!visible) {
        condition_at = 0;
        if (touch_pose && monitor_picture) {
            monitor->WristTouch();
            lay(*touch_pose, render::kTouchWidth, render::kTouchHeight);
        }
        return;
    }

    if (before != levels.condition)
        condition_at = before != core::StaminaState::Unknown && levels.condition != core::StaminaState::Unknown ? now : 0;
    const auto glow = condition_at && now >= condition_at ? std::min<std::uint64_t>((now - condition_at) / 30, 4) : 4;
    const auto battery = FollowBattery(now);  // in a cab or on a motorcycle: one more line
    const auto suit = FollowSuitBattery(always_actor ? always_actor : player, now);  // what the rings on the gloves show
    monitor->WristMonitor(levels, body->unstable(), static_cast<unsigned>(glow), battery, suit);
    lay(*place, render::kMonitorWidth, render::MonitorHeight(battery.Visible() + suit.Visible()));
    overlay.shown = [this, driving = battery.Visible()] {
        monitor_ready = true;
        if (driving) WristBattery().Drew();
    };
}

static core::WristCargo WristCargoAt(const void* actor) {
    static const auto tables = decima::ResolveHandTables();
    static const auto load_tables = decima::ResolveCargoLoadTables();
    if (!actor || !tables) return {};
    const auto player = reinterpret_cast<std::uintptr_t>(actor);
    const auto slots = [&] {
        return std::array{decima::PlayerSlot(player, decima::kBackSlot, *tables),
                          decima::HandSlot(player, 0, *tables), decima::HandSlot(player, 1, *tables)};
    };
    const auto addresses = slots();
    using Slot = std::optional<decima::SlotPieces>;
    const auto read = [&] {
        return std::array{decima::ReadSlotPieces(addresses[0]), decima::ReadSlotPieces(addresses[1]),
                          decima::ReadSlotPieces(addresses[2])};
    };
    const auto first = read();
    const auto load = load_tables ? decima::ReadCargoLoad(player, *load_tables) : decima::CargoLoad{};
    const auto second = read();
    const auto latest = slots();
    if (RestPlayer(GetTickCount64()) != actor) return {};
    std::array<Slot, 3> confirmed{};
    for (std::size_t i = 0; i < confirmed.size(); ++i)
        if (addresses[i] == latest[i] && first[i] == second[i]) confirmed[i] = first[i];

    return WristCargoFrom(confirmed, load);
}

// On wheels the native HUD faces the vehicle even when the driver looks out of a side window.
void VrSession::Output::ShowPanel(bool open, bool aiming, const xr::StereoFrame& frame, std::atomic<std::uint64_t>& notices,
                                  WristTrace& trace) {
    sight_ready = false;
    goal_ready = false;
    details_ready = false;
    const auto now = GetTickCount64();
    if (aiming || open) {
        ClearWrist(now, aiming && !open && always_pose);
        wrist_block = aiming ? WristBlock::Action : WristBlock::Context;
        overlays[1].draw = nullptr;
    }
    if (aiming && !entry_line && entry_kind == render::Interaction::CargoDoesNotFit) entry.reset();
    const bool wrist = wrist_screen && !open && panel_picture && !gear.open();
    const bool details = wrist;
    const auto* player = (monitor_pose || details) ? RestPlayer(now) : nullptr;
    PlaceMonitor(player, now, trace);
    RefreshOrders(details ? player : nullptr, now);
    const auto objective = goal.Follow(now, player, details, [] {
        static const auto tables = decima::ResolveMissionTables();
        return tables ? decima::ReadMissionGoal(*tables) : decima::MissionGoal{decima::GoalState::Tables};
    });
    const auto* cargo_actor = details ? player : nullptr;
    if (cargo_actor != cargo_player || (cargo_actor && (now < cargo_at || now - cargo_at >= 250))) {
        cargo = cargo_actor ? WristCargoAt(cargo_actor) : core::WristCargo{};
        cargo_player = cargo_actor;
        cargo_at = now;
    }
    const auto& right = controllers.pose.right.grip.pose;
    const auto muzzle = aiming ? CurrentMuzzle(body->sight_model()) : std::nullopt;
    const auto sight = aiming ? core::GunSight(core::HeadFromEyes(xr::ToEyes(frame.views)), right,
                                                muzzle ? std::optional(muzzle->line) : std::nullopt) : std::nullopt;
    auto& overlay = overlays[kPanelPlace];
    overlay.attached_to.reset();
    overlay.keep = open && panel->CanKeep();  // never carry over another page or a different use of this slot
    overlay.draw = overlays[kRayPlace].draw = nullptr;
    const auto count = scope.shown() || gear.open() ? 0 : photo.left(now);
    const bool idle = !open && !scope.shown() && !wrist_screen && !sight && !compass.heading() && !entry && !project_label && !ladder_dot && !edge_light && !lean_light.side() && !cargo_view.list_shown() && !cargo_view.label() && !prompts.shown() && !count && !like_sign.plane && !tip.shown && !tip.wheel.card();
    const auto observer = Observer(core::HeadFromEyes(xr::ToEyes(frame.views)), idle && panel_picture && xr::Tracked(frame, true), now);
    if ((idle && !observer) || !panel_picture) return;
    auto place = panel->plane();
    overlay.image_width = overlay.width = render::kPanelWidth;
    overlay.image_height = overlay.height = render::kPanelHeight;
    overlay.shown = {};
    if (open) {
        overlay.shown = [this] { panel->Drew(); };
    } else if (scope.shown()) {
        overlays[1].draw = overlays[2].draw = nullptr;  // the arm with the watch is not in this picture
        const auto ring = Scope::RingFor(drawn);
        const auto gaze = scope.hint() && picture ? scope.GazeOf(picture->head.serial) : std::nullopt;  // while it is open from the wheel
        const auto marked = MarksInCircle(gaze, body->GripsToTracking(core::HeadFromEyes(xr::ToEyes(frame.views))), now);
        panel->ui().Scope(ring.radius, scope.aims(), scope.hint(), scope.marks(), marked);
        overlay.width = overlay.height = render::kWheelSize;
        overlay.shown = [] { ++g_scope_frames; };
        place = ring.plane;
    } else if (wrist_screen && gear.open()) {
        // Equipment borrows the watch, never the settings panel or another layer.
        overlays[1].draw = overlays[2].draw = nullptr;
        panel->ui().GearWheel(gear.rows().value_or(core::GearList{}), gear.selected(), gear.ray(), tip.wheel.cue());
        overlay.width = overlay.height = render::kWheelSize;
        if (gear.rows()) overlay.shown = [this] { gear.Drew(); };
        const float size = render::kWheelSize * core::WristScreen::kPixel;
        place = {*wrist_screen, size, size};
        // The line of light from the right hand to the item that it points at, over the wheel. One picture for good.
        const auto point = ray_strip ? gear.line() : std::nullopt;
        const auto line = point ? xr::LayWheelRay(place, controllers.pose.right.aim.pose.position, *point,
                                                  core::HeadFromEyes(xr::ToEyes(frame.views)).position) : std::nullopt;
        if (line) {
            auto& ray = overlays[kRayPlace];
            ray.plane = {xr::ToXr(line->pose), line->width, line->height};
            ray.width = render::RayStrip::kWide, ray.height = render::RayStrip::kLong;
            ray.pixels = {1, {0, 0, ray.width, ray.height}, 1};
            ray.draw = [this](ID3D12Resource* image) {
                std::string error;
                bool recorded = false;
                return gpu->TryOverlay([&](ID3D12GraphicsCommandList* list) { recorded = ray_strip->Record(list, image); }, error) && recorded;
            };
        }
    } else if (ladder_dot) {
        panel->ui().LadderAimDot();
        overlay.width = overlay.height = render::kAimDotSize;
        place = core::LadderAimDot({*ladder_dot, core::HeadFromEyes(xr::ToEyes(frame.views)).position});
    } else if (cargo_view.list_shown()) {
        place = cargo_view.DrawList(panel->ui(), overlay.width, overlay.height);
        overlay.shown = [] { ++g_cargo_list_frames; };
    } else if (count) {
        panel->ui().PhotoCount(count);
        overlay.width = overlay.height = render::kCountSize;
        overlay.shown = [] { ++g_count_frames; };
        place = core::CountBelow(core::HeadFromEyes(xr::ToEyes(frame.views)));
    } else if (wrist_screen) {
        // The current step, or the long-term goal without one, or the first order when the game names neither.
        const bool step = main_order && (main_order->current || objective.empty());
        const auto way = main_order && main_order->current && core::Ideas::On(core::Idea::Goal) ?
            goal_sign.Follow(*wrist_screen, core::HeadFromEyes(xr::ToEyes(frame.views)), *body, now) : core::GoalArrow{};
        const bool from_map = panel->ui().WristOrders(step ? std::string_view(main_order->action) : objective, cargo, wrist, way, tip.wheel.cue());
        if (wrist) overlay.shown = [this, from_map] {
            details_ready = true;
            goal_ready = from_map;
        };
        overlay.width = render::kOrdersWidth;
        overlay.height = wrist ? render::kOrdersHeight : render::kEarOrdersHeight;
        place = {*wrist_screen, overlay.width * core::WristScreen::kPixel, overlay.height * core::WristScreen::kPixel};
    } else if (sight) {
        panel->ui().Sight();
        overlay.width = overlay.height = 64;
        place = {*sight, 0.30f, 0.30f};
        if (body->current_grip() && TracedShots().Active(frame.view_tick)) {
            presented = {frame.view_tick, frame.view_serial, right, sight->position, xr::ToEyes(frame.views),
                         LensOf(frame, 1).fields, muzzle};
            overlay.shown = [this] { sight_ready = true; };
        }
    } else if (compass.heading()) {
        const auto head = core::HeadFromEyes(xr::ToEyes(frame.views));
        place = core::CountBelow(head);
        const auto way = compass.Arrow(head, *body, now, core::Ideas::On(core::Idea::Goal));
        overlay.width = panel->ui().RideCompass(*compass.heading(), way);
        overlay.height = render::kCompassHeight;
        overlay.shown = [this] { compass.Drawn(); };
        place.width = overlay.width * .0016f;
        place.height = overlay.height * .0016f;
    } else if (const auto pulled = lean_light.side()) {
        panel->ui().LeanLight(*pulled, lean_light.strength());
        overlay.width = render::kLeanWidth;
        overlay.height = render::kLeanHeight;
        place = core::LeanLight(core::HeadFromEyes(xr::ToEyes(frame.views)), *pulled);
    } else if (like_sign.plane) {  // over the prompt that he has just answered, for a moment
        panel->ui().LikeSign();
        overlay.width = overlay.height = render::kCountSize;
        place = *like_sign.plane;
    } else if (prompts.shown()) {  // before the X alone, which is one of them
        place = prompts.Draw(panel->ui(), overlay.width, overlay.height);
    } else if (entry) {
        if (entry_line) panel->ui().ZiplineGuide(entry_line->selected, entry_line->count);
        else panel->ui().InteractionGuide(entry_kind);
        overlay.width = render::kRideWidth;
        overlay.height = render::kRideHeight;
        place = *entry;
        if (!entry_line && render::IsRoomGuide(entry_kind)) {
            overlay.attached_to = 1;  // draw and turn with the room's own marks
            overlay.shown = [kind = entry_kind] { RoomCaptionShown(kind); };
        } else if (!entry_line && entry_kind != render::Interaction::CargoDoesNotFit) overlay.shown = [&notices] { ++notices; };
    } else if (cargo_view.label()) {
        place = cargo_view.DrawLabel(panel->ui(), overlay.width, overlay.height);
        overlay.shown = [] { ++g_cargo_label_frames; };
    } else if ((tip.shown || tip.wheel.card()) && !project_label && !edge_light) {
        if (tip.wheel.card()) panel->ui().WheelTip(tip.wheel.cue());
        else panel->ui().Tip(*tip.shown);
        overlay.width = render::kTipWidth;
        overlay.height = render::kTipHeight;
        place = tip.plane;
        overlay.shown = [this, &notices, now] { ++notices; tip.wheel.Drew(now); };
    } else if (observer) {
        panel->ui().Observer(*observer);
        overlay.width = overlay.height = render::kCountSize;
        place = core::CountBelow(core::HeadFromEyes(xr::ToEyes(frame.views)));
    } else if (!project_label) {
        overlay.width = panel->ui().EdgeLight(edge_light->left, edge_light->right, edge_light->apart / core::kEdgeLightWidth);
        overlay.height = render::kEdgeHeight;
        place = edge_light->plane;
    } else {
        const auto& [preview, label_plane] = *project_label;
        if (preview.mark) panel->ui().PlaceMark(preview.refused);
        else if (!panel->ui().ProjectGuide(preview.category, preview.can_cycle)) return;
        overlay.width = preview.mark ? render::kMarkWidth : render::kProjectWidth;
        overlay.height = preview.mark ? render::kMarkHeight : render::kProjectHeight;
        place = label_plane;
        overlay.shown = [] { ++g_preview_guides; };
    }
    overlay.pixels = {panel->ui().picture(), {0, 0, overlay.width, overlay.height}, 1};
    overlay.plane = {xr::ToXr(place.pose), place.width, place.height};
    overlay.draw = [this](ID3D12Resource* image) {
        std::string error;
        bool recorded = false;
        const bool ran = gpu->TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = panel_picture->Record(list, panel->ui().draw_data(), image, error);
        }, error);
        return ran && recorded;
    };
}

// Where the subtitles, the prompts and the wrist's parts stand in this frame, and how bright. On the session's thread, before
// the overlays are drawn.
void VrSession::PlaceHud(const xr::StereoFrame& frame, const core::Fit& fit, bool menu) {
    auto& out = *output_;
    if (!out.hud_blit && out.hud_blit_made.valid() &&
        out.hud_blit_made.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        out.hud_blit = out.hud_blit_made.get();
    }
    const auto now = GetTickCount64();
    // The game's picture, with its head known: both eyes, or the screen that stands in their place.
    // In its own scope the game lays a dark sheet with a hole over the whole interface, and any strip of it would show that shade.
    const bool scoped = out.picture && !out.picture->flat && (out.scope.shown() || g_scope_gate.Narrow(now));
    const bool showing = xr::Tracked(frame, true) && out.hud_blit && out.picture && out.drawn.poses && !scoped;
    // Only over both eyes: a menu or a scene on the screen already shows the subtitles and the wrist whole.
    const bool tracked = showing && (!out.picture->flat || out.picture->halves);  // both eyes on that screen have none of it either
    const auto eyes = xr::ToEyes(frame.views);
    const auto newest = [&](std::size_t part) {
        const auto ring = hud_[part].load();
        if (ring && out.own) return out.own->Newest(*ring, part, out.hud_pictures[part]);
        return ring ? ring->Newest(out.hud_pictures[part]) : render::RegionNewest{};
    };

    const auto subtitles = newest(0), prompts = newest(3);
    const bool upper = prompts.holds == render::Holds::Text && prompts.box.width;
    const bool lower = !upper && subtitles.holds == render::Holds::Text && subtitles.box.width;
    const bool offered = upper || lower;
    const auto& source = lower ? subtitles : prompts;
    const auto scene = out.scene_prompts.Follow({.front = out.exploring ? decima::SceneFront::Covered : FrontOfScene(),
                                                .native = out.picture && out.picture->flat && !out.picture->halves,
                                                .sample = offered && source.picture ? source.picture->id : 0,
                                                .cut = upper && prompts.picture && CutOff(prompts.box, prompts.picture->width),
                                                .ear = out.body->at_menu_ear(),
                                                .labels = upper && prompts.detached}, now);
    NoteSceneAsks(scene.asks, scene.full);
    out.subtitle_place.Set(fit.Get(core::FitKey::SubtitleDistance), fit.Get(core::FitKey::SubtitleBelow));
    const auto below = out.subtitle_place.Follow(eyes, now);
    const float light = out.subtitles_appear.Follow(tracked && subtitles.holds == render::Holds::Text && !subtitles.box.width, now);
    const float distance = fit.Get(core::FitKey::SubtitleDistance) / core::SubtitlePlace::kDistance;
    const float interface_height = source.picture ? source.picture->height / (lower ? core::kSubtitleBand : core::kPromptBand) : 0;
    const auto size = core::PromptView::Of(source.box, interface_height);
    const float width = size.width * distance;
    prompt_box_ = offered ? source.box.width << 16 | source.box.height : 0;
    // A lower action uses its own sampled subtitle texture and slot. Keep the upper offer first and never draw it twice.
    const auto hint = out.prompt_place.Follow(eyes, now, showing && offered && width > 0 && scene.overlay, fit.Get(core::FitKey::SubtitleDistance),
                                             fit.Get(core::FitKey::SubtitleBelow), size.height, light > 0 && !subtitles.box.width);
    const float prompt_light = hint ? 1.0f : 0.0f;
    const auto speech_light = subtitles.box.width || scoped || !scene.overlay ? 0.f : light;
    out.ShowPart(0, subtitles, lower ? prompt_light : speech_light, lower ? hint.value_or(below) : below,
                 lower ? width : core::SubtitlePlace::kWidth * distance, subtitles.box);
    out.ShowPart(3, prompts, upper ? prompt_light : 0.f, hint.value_or(core::Pose{}), width, prompts.box);
    subtitles_hold_ = static_cast<int>(subtitles.box.width ? render::Holds::Nothing : subtitles.holds);
    subtitles_light_ = speech_light;
    if (!lower && out.overlays[0].draw) ++subtitle_frames_;
    prompt_hold_ = static_cast<int>(offered ? render::Holds::Text :
                                    prompts.holds == render::Holds::Text ? render::Holds::Nothing : prompts.holds);
    const bool draws_prompt = offered && !!out.overlays[lower ? 0 : 3].draw;
    prompt_light_ = draws_prompt ? prompt_light : 0.0f;
    if (draws_prompt) out.overlays[lower ? 0 : 3].shown = [this] { ++prompt_frames_; };

    const bool world = out.picture && out.drawn.poses && !out.picture->flat && !menu && !panel_open_ &&
                       out.exploring && ports_.exploring() && out.body->head_taken();
    NameWorldButtons(out.body->world_buttons() && !menu && !panel_open_, out.controllers.input.left.active || out.controllers.input.right.active, now);
    const auto head = core::HeadFromEyes(eyes);
    const auto* walker = world ? RestPlayer(now) : nullptr;
    out.body->SetBreathOpen(ReadBreathGate(walker));
    out.body->SetWheel(out.gear.busy(), out.gear.fist());
    out.body->SetFlatScreen(out.picture && out.picture->flat && out.shown.light == 1 && core::Ideas::On(core::Idea::Touch));
    out.body->SetRun(ReadRun(walker));
    out.body->SetBoardTurbo(world ? KneeTurbo(now) : std::nullopt);
    WantArmPace(walker && out.body->arms_run(), now);
    // On the way back after a death he has no arm with a watch, and what the game marks is his body (issue 114).
    const bool room = world && RoomShown(), apart = world && OutOfBody();
    const bool facing = out.PrepareWrist(world && !room && !apart && out.shown.light == 1, xr::Tracked(frame, true), head, now);
    // Beside the flat screen the watch says that a finger on it does something there.
    const auto& watch = out.controllers.pose.left.grip;
    out.touch_pose.reset();
    if (out.body->hears_screen() && xr::Tracked(frame, true) && watch.valid && watch.tracked)
        out.touch_pose = out.monitor_roll.Follow(core::WristPanel(watch.pose), core::Rotate(head.orientation, {0, 1, 0}), now);
    if (!out.touch_pose || !out.touch_facing.Follow(head.position, *out.touch_pose)) out.touch_facing.Drop(), out.touch_pose.reset();
    const auto& armed = out.controllers.pose.right.grip;  // the gun follows the right hand
    const bool hand_free = world && out.shown.light == 1 && xr::Tracked(frame, true) && out.controllers.focused && !out.gear.open() && !out.scope.shown();
    const bool hand = hand_free && out.controllers.input.right.active && armed.valid && armed.tracked;
    const bool arm = hand_free && out.controllers.input.left.active && watch.valid && watch.tracked;
    const auto spray = world ? out.body->spray_state() : core::SprayState{};
    spray_ = spray;
    const auto counter = spray.held ? (arm ? std::optional(watch.pose) : std::nullopt) : (hand ? std::optional(armed.pose) : std::nullopt);
    out.ammo.Place(out.overlays[4], *out.gpu, counter, head, spray, now);
    PlaceDarkSign(out.overlays[4], *out.gpu, out.ammo, out.picture && out.picture->flat && xr::Tracked(frame, true), eyes, fit.language(), now);
    auto& photo_slot = out.overlays[out.kCardPlace];
    out.photo_card.Place(photo_slot, *out.gpu, arm ? std::optional(watch.pose) : std::nullopt, head, now);
    const bool fps = fit.On(core::FitKey::FpsOverlay);
    if (fps && !out.fps.tried()) {
        std::string error;
        auto* const queue = out.own ? out.own->queue() : queue_.Get();
        if (!out.fps.Open(device_.Get(), queue, static_cast<DXGI_FORMAT>(out.session->plan().color_format), error) && ports_.log)
            ports_.log("no FPS counter: " + error);
    }
    if (fps && hand_free && !scoped && lens_ && !out.photo.left(now) &&
        out.fps.Place(photo_slot, *out.gpu, eyes, lens_->fields, fit.language(), Panel::HeadsetHz(display_period_ns_))) {
        photo_slot.shown = [this, sample = out.fps.reading()] {
            ++fps_frames_;
            fps_rates_.store(sample, std::memory_order_relaxed);
        };
    } else if (out.fps.active()) {
        out.fps.Hide();
        fps_rates_ = core::FpsReading{};
    }
    const bool seen = facing && (out.wrist_look || out.gear.open()) && out.panel_picture;
    if (seen && !out.wrist_screen) out.screen_place.Restart();
    out.wrist_screen = seen ? std::optional(out.screen_place.Follow(eyes, now)) : std::nullopt;
    const bool wanted = seen && !out.gear.open();
    const auto& grip = out.controllers.pose.left.grip;
    out.reader.Follow(wanted, grip.pose.position, head, now);
    wrist_seen_ = facing || seen;
    wrist_light_ = facing || seen ? 1.f : 0.f;
    const bool available = !wrist_seen_ && !out.gear.owns_stick() && out.controllers.focused;
    const bool line_visible = showing && !menu && !panel_open_ && available;
    // What the pad offers, for the count in the status and for a low hand that collects. On a ride too, where he can also pick up.
    offers_.Follow(world && out.rides && !AnotherCamera() ? PlayerEntity() : nullptr, now, [&](const void* player) {
        const auto address = reinterpret_cast<std::uintptr_t>(player);
        const auto offers = decima::ReadMechanicsOffers(address, *out.rides);
        if (offers) out.prompts.Look(now, decima::ReadPrompts(address, *out.rides, *offers), offers->pad, ports_.ask);
        return offers;
    });
    out.body->SetCollects(walker && offers_.collects() && core::Ideas::On(core::Idea::Collect));
    out.body->SetRidePiece(RidePieceBeside(now));
    out.body->SetPrompts(out.prompts.Offered(walker != nullptr, now));
    out.prompts.Place(out.body->prompt_pick(), eyes, walker && available && out.panel_picture && out.shown.light == 1);
    out.OfferApart(world, now);
    out.PlaceEntry(world && xr::Tracked(frame, true) && available, line_visible, draws_prompt, speech_light > 0, eyes, fit, now);
    if (room && out.panel_picture && out.room_ring.card()) out.entry = out.room_ring.card(), out.entry_kind = render::Interaction::RingTerminal;
    if (const auto card = NoPauseCard(xr::Tracked(frame, true) && out.panel_picture && !panel_open_, ports_.exploring(), SceneRefusedPauseAt(), eyes, now)) {
        out.entry = card;
        out.entry_kind = SceneIsClear() && offered && tracked ? render::Interaction::SceneRead : render::Interaction::SceneNoPause;
        out.entry_line.reset();
    }
    ride_action_ = static_cast<unsigned>(out.ride.source());
    ride_disabled_reason_ = out.ride.disabled_reason();

    out.project_label.reset();
    out.ladder_dot = hand_free && available && !out.entry ? out.body->HeadLadderPreview() : std::nullopt;
    const auto& aim = out.controllers.pose.right.aim;
    // The game's prompts now stand in first person too, lower in the view. They do not take this away from its place.
    if (world && out.shown.light == 1 && available && !out.entry && aim.valid && aim.tracked &&
        xr::Tracked(frame, true)) {
        const auto sent = out.body->Ahead(xr::Hand::Right, aim.pose);  // as the game was given it
        if (const auto centred = out.body->PlacementAim(sent)) {
            const auto player = reinterpret_cast<std::uintptr_t>(RestPlayer(now));
            if (const auto preview = CurrentPreview(player, now, out.body->kept_aim().value_or(*centred))) {
                const auto to_tracking = core::TrackingToWorld(sent, *centred);
                const auto target = core::TransformPose(to_tracking, {{}, preview->target}).position;
                constexpr auto aspect = static_cast<float>(render::kProjectWidth) / render::kProjectHeight;
                if (const auto label = preview->mark ? core::MarkPreview(head, target) : core::LabelAbovePreview(head, target, aspect))
                    out.project_label.emplace(*preview, *label);
            }
        }
    }

    const bool sees_lean = world && out.shown.light == 1 && available && xr::Tracked(frame, true) && fit.On(core::FitKey::LeanLight);
    out.lean_light = sees_lean ? out.body->lean(frame.view_tick) : core::LeanPull{};

    out.edge_light.reset();
    if (world && out.shown.light == 1 && available && !out.entry && !out.project_label && xr::Tracked(frame, true)) {
        out.edge_light = core::LightEdge(head, out.body->TrackedGlows(head));
    }
    out.like_sign.Follow(out.body->liked() ? armed : watch, head, world && !panel_open_ && out.shown.light == 1 && xr::Tracked(frame, true), now);
    if (out.for_player) {
        const int saved = fit.WheelTutorial();
        const bool disabled = !fit.GuideClosed() || !fit.On(core::FitKey::TipsWhen);
        const bool due = saved != core::WheelTutorial::kDone && (saved != core::WheelTutorial::kPractice || seen);
        const bool safe = !disabled && due && walker && !room && !apart && (seen || (speech_light <= 0 && !draws_prompt)) &&
                          out.controllers.focused && xr::Tracked(frame, true) && out.shown.light == 1 && out.panel_picture &&
                          out.controllers.input.left.active && out.controllers.input.right.active &&
                          watch.valid && watch.tracked && armed.valid && armed.tracked &&
                          !out.entry && !out.project_label && !out.edge_light && !out.lean_light.side() &&
                          !out.prompts.shown() && !out.cargo_view.list_shown() && !out.cargo_view.label() &&
                          !out.scope.shown() && !out.photo.left(now) && !out.like_sign.plane && !out.compass.heading() &&
                          CalmWalk(now, out.body->gun_requests());
        const core::WheelMoment moment{
            .safe = safe,
            .free = (out.body->hand_free(0) && out.body->hand_free(1)) ||
                    (out.body->gun_in_hand() && !out.body->left_hand_full() && !out.body->magazines().pickup),
            .wrist = seen,
            .ready = out.gear.ready(),
            .next_page = out.pages_input.has_next(),
            .wheel = out.gear.tutorial_cue(),
            .chosen = out.gear.TakeEquipmentChoice(),
            .disabled = disabled,
        };
        const int next = out.tip.wheel.Follow(saved, moment, now);
        if (next != saved) out.panel->SetWheelTutorial(next);
    }
    out.OfferTip((world || (out.picture && out.picture->flat)) && !panel_open_ && xr::Tracked(frame, true) && out.shown.light == 1, eyes, fit, now, ports_);

    // The game's notices go on in first person, small in the corner. Without this they wait in line, and hold up the way back (issue 114).
    // They go on only while something can be drawn: one that ran out in the dark of a scope, or behind this menu, was never seen.
    const auto wish = static_cast<core::NoticeWish>(fit.Get(core::FitKey::GameNotices));
    const bool corner = world && wish != core::NoticeWish::None;
    // While he aims a gun the headset had nothing of one that the game had up (his test of 25 December 2026, 17:38 and 31:46; the reason
    // is not known), so they wait for the gun to come down as well.
    if (corner && tracked && !out.body->sight()) AskForNotices(now);
    const auto notice = newest(2);
    const auto news = out.news.corner.Follow(eyes, now, corner && tracked && LastForcedView(now).notices && WantsNoticeNow(wish, now),
                                               notice.picture ? notice.picture->id : 0, notice.box, notice.picture ? notice.picture->height : 0);
    const bool words = out.news.words.Follow(world && core::Ideas::On(core::Idea::CargoWords) ? NewsView::Scans() : std::nullopt, now);

    const auto image = newest(1);
    // For the left ear, a distant mark or a scan, match the game's lens so marks stay on their targets.
    const bool listens = out.body->shows_interface() || (out.scope.shows_marks(now) && !out.scope.shown() && available);
    const bool ear = world && out.shown.light == 1 && xr::Tracked(frame, true) && !seen && !out.gear.owns_stick() &&
                     (listens || (words && !out.scope.shown() && available));
    // In the room keep the marks and focused action. On the way back keep the prompt to return to the body.
    const bool places = (room || apart) && out.shown.light == 1 && xr::Tracked(frame, true);
    const auto visor = ear && !places && !out.body->sight() && !out.scope.shown() && !out.cargo_view.list_shown() && !out.photo.left(now)
                           ? out.body->ride_visor() : xr::RideVisor::Hidden;
    // Full takes the same native path as on foot. Only a compact compass that reached both eyes replaces the dial.
    const bool compact = visor == xr::RideVisor::Compact && out.panel_picture;
    out.compass.Point(compact ? RideHeading(head, *out.body, now) : std::nullopt);
    const bool whole = out.reader.Whole(ear || places, image.picture ? image.picture->id : 0, image.picture ? image.picture->tag : 0);
    AimRideMark(visor == xr::RideVisor::Full && whole && LastForcedView(now).marks, now);
    AimCompassMark(ear && !places && available && whole && LastForcedView(now).marks && out.body->shows_interface() &&
                   visor == xr::RideVisor::Hidden && !out.scope.shown() && !out.body->sight() && !out.cargo_view.list_shown() &&
                   !out.photo.left(now) && out.body->hand_free(0) && out.body->hand_free(1), now);
    if (ear || places) {
        if (!places && !out.compass.heading()) AskForMarks(now, listens ? CompassRequest::Native : CompassRequest::Keep);
        out.overlays[0].draw = out.overlays[3].draw = nullptr;  // both are in the whole picture already, and so are the notices
        // Most of what is marked is far. At 2 m the bob of his walk moved the markings against it by .22 degrees in one of ten
        // pairs (S017, 9:07 to 9:50), and each eye saw them .9 degrees beside it.
        const float away = listens || places ? 8.f : core::SensorWords::kAway;
        const auto* own = image.picture ? HeadOfMarks(out.sent, image.picture->head) : nullptr;
        const auto& fov = own ? own->fov : out.drawn.fov;
        const auto& poses = own ? own->poses : *out.drawn.poses;  // the head that these markings were placed for, or the picture's
        marks_apart_ = own ? static_cast<int>(1000 * TurnApart(xr::ToCore(own->poses[0]).orientation, xr::ToCore((*out.drawn.poses)[0]).orientation)) : -1;
        const auto game = CameraOfMarks(own ? own->serial : out.picture->head.serial, now);  // the headset's lens only until the game's has been read
        const float half = game ? game->across : std::max(std::tan(-fov[0].angleLeft), std::tan(fov[1].angleRight));
        const auto over = core::InterfaceOver(core::HeadFromEyes({xr::ToCore(poses[0]), xr::ToCore(poses[1])}),
                                              game ? std::optional(game->turn) : std::nullopt, half, 1, away);
        out.ShowPart(1, image, whole ? 1.f : 0.f, over.pose, over.width);
        if (room && whole && own && own->tracked && own->epoch == frame.view_epoch && game && game->caption && game->caption->place == RoomShown() &&
            out.overlays[1].draw && !out.overlays[4].draw && available && out.panel_picture && !out.entry && !out.entry_line && !out.gear.open() &&
            !scoped && !offered && !out.tip.shown && !out.tip.wheel.card() && !out.cargo_view.label() && !out.project_label && !out.edge_light) {
            std::optional<core::Pose> turn;
            if (out.drawn.poses && out.drawn.projection_turn) turn = xr::TurnBetweenEyes(*out.drawn.poses, (*out.drawn.projection_turn)[0]);
            out.entry = game->caption->Place(out.overlays[1], away, speech_light > 0 || subtitles.holds == render::Holds::Text, frame, photo_slot, turn);
            if (out.entry) out.entry_kind = game->caption->guide;
        }
        if (out.overlays[1].draw) out.overlays[1].shown = [this, apart, places, listens] { ++(apart ? way_frames_ : places ? room_frames_ : listens ? ear_frames_ : word_frames_); };
        out.overlays[1].as_sent = true;  // drawn for this look only: on the way from the last one the markings would shake
        if (out.overlays[1].draw && frame_generation_)  // as big as both eyes together: OFXR must not hold memory to make it up
            out.overlays[1].speck = [&out](ID3D12Resource* speck) { return out.DrawHud(1, speck, {1, {0, 0, 16, 16}, 0}); };
        return;
    }
    const bool show = wanted && image.picture && image.holds != render::Holds::Unknown &&
                      out.reader.Current(image.picture->tag, image.picture->id, image.holds == render::Holds::Text) &&
                      image.holds == render::Holds::Text;
    auto at = out.wrist_screen.value_or(core::Pose{});
    const float scale = core::WristScreen::kPixel;
    if (show) {
        const float above = (render::kOrdersHeight + image.picture->height) * scale / 2 + core::WristScreen::kGap;
        at.position = at.position + core::Rotate(at.orientation, {0, above, 0});
    }
    out.ShowPart(1, image, show ? 1.f : 0.f, at, show ? image.picture->width * scale : 0);
    if (facing || seen || show) ++wrist_frames_;
    if (seen && out.wrist_look) ++wrist_upper_frames_;  // what he reads there, over the gauges
    if (show) return;
    // The wrist does not use its overlay now, so the corner can.
    out.ShowPart(2, notice, news ? news->light : 0.f, news ? news->plane.pose : core::Pose{}, news ? news->plane.width : 0.f,
                 news ? news->box : core::PixelRect{}, 1);
    if (out.overlays[1].draw) out.overlays[1].shown = [this] { ++notice_frames_; };
}
