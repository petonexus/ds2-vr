// Brings both eyes up whenever the game can draw them, and keeps them up. Everything here is a step that may be refused.
void VrSession::Lead(std::uint64_t now) {
    auto& out = *output_;
    if (now < out.lead_at) return;
    out.lead_at = now + 50;
    if (now - out.count_at >= 1000) {
        const auto pairs = pairs_.load();
        rate_ = out.count_at ? (pairs - out.counted) * 1000 / (now - out.count_at) : 0;
        out.count_at = now;
        out.counted = pairs;
    }
    // A menu and a scene have a camera of their own, and leave the player where they were.
    const bool released = !out.release.valid() || out.release.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    const bool world = ports_.exploring(), resting = back_.Resting(world, Pictures(), now), exploring = released && world && !resting;
    const auto release_camera = [&] {
        out.release = std::async(std::launch::async, [ask = ports_.ask] { ask("viewpoint off"); });
    };
    if (exploring != out.exploring) {
        if (exploring) out.body->Return(now);
        else if (released) {
            NoteBoardEntryRelease(now);
            release_camera();
        }
        out.exploring = exploring;
    }
    out.pages = ports_.ask("menu");
    auto stick = !exploring ? core::MenuStick::Other : RoomShown() ? core::MenuStick::Room : core::MenuStick::Analog;
    if (!exploring && Has(out.pages, "\"terminal_map\": true")) stick = core::MenuStick::TerminalMap;
    else if (!exploring && Has(out.pages, "\"route_map\": true")) stick = core::MenuStick::RouteMap;
    else if (!exploring && Has(out.pages, "\"directional_list\": true")) stick = core::MenuStick::List;
    else if (!exploring && Has(out.pages, "\"ready\": false")) stick = core::MenuStick::Changing;
    out.body->OnMenu(stick);
    std::string pair;
    // The game takes a head only once its camera is being observed, and draws a pair only with a head.
    const auto scene = released && !world ? ports_.scene() : SceneWay::Flat;
    if ((exploring || scene != SceneWay::Flat) && !out.observing) {
        out.observing = Has(ports_.ask("view start"), "\"ok\": true") && Has(ports_.ask("view build start"), "\"ok\": true");
    }
    // A renewed, running pair needs no camera report. A refusal or interruption still takes the full recovery path.
    auto kept = exploring || !scene_.FellBack() ? ports_.ask("view pair keep") : std::string();
    bool resample = false, sampled = false;
    auto attempt = RoomReturn::Attempt::Idle;
    std::string block;
    if (exploring && out.body->head_taken()) {
        pair = Has(kept, "\"ok\": true") && Has(kept, "\"requested\": true") ? std::move(kept) : ports_.ask("view pair");
        if (!Has(pair, "\"requested\": true") && !Has(pair, "\"restoring\": true")) {
            if (Has(pair, "\"state\": \"ready\"")) {
                const auto run = ports_.ask(soon_ || pairs_ ? "view pair run soon" : "view pair run");
                resample = Has(run, "no valid sample") || Has(run, "sampled route changed");
                if (Has(run, "\"ok\": false") && !Has(run, "\"requested\": true") && !Has(run, "\"restoring\": true")) {
                    block = core::JsonString(run, "stereo_block");
                    // A camera release cannot repair dynamic resolution, scaling or an unsupported renderer profile.
                    if (block.empty() || block == "sample" || block == "viewport") attempt = RoomReturn::Attempt::Refused;
                }
                if (block == "viewport") resample = true;
                pair = run;
            } else if (Has(pair, "\"state\": \"pending\"") || Has(pair, "\"state\": \"building\"")) {
                attempt = RoomReturn::Attempt::Sampling;
            } else {
                if (Has(pair, "\"state\": \"builder refused\"") || Has(pair, "\"state\": \"route lost\"") ||
                    Has(pair, "\"state\": \"expired\"")) block = "sample";
                const auto next = ports_.ask("view pair sample");
                // A repeated reply or a failed request for a replacement is not another failed build.
                if (Has(pair, "\"state\": \"builder refused\"") && Has(pair, "\"retry_builder\": true")) {
                    const auto id = StereoWatch::Sample(pair);
                    if (id > out.last_builder_refusal && Has(next, "\"ok\": true") && Has(next, "\"state\": \"pending\"") &&
                        StereoWatch::Sample(next) > id) {
                        out.last_builder_refusal = id;
                        attempt = RoomReturn::Attempt::Refused;
                        sampled = true;
                    }
                }
            }
        }
    }
    // Only a failed start with a head, no active pair and no pending restore reaches recovery.
    const bool room_screen = world && out.shown.flat && eyes_after_ && RoomShown();
    if (panel_open_ || !out.controllers.focused || out.shown.light != 1) attempt = RoomReturn::Attempt::Idle;
    const auto step = out.room_return.Follow(room_screen, attempt, room_screen ? Pictures() : 0, pairs_, now);
    if ((resample && step != RoomReturn::Step::Release) || (step == RoomReturn::Step::Sample && !sampled)) ports_.ask("view pair sample");
    if (step != RoomReturn::Step::Wait) {
        const bool sample = step == RoomReturn::Step::Sample;
        if (ports_.log) ports_.log(std::string("VR: room stereo refused, ") + (sample ? "resampling: " : "releasing camera: ") +
                                  core::JsonString(pair, "why"));
        if (!sample) {
            out.exploring = false;
            out.body->OnMenu(core::MenuStick::Other);
            release_camera();
        }
    }
    if (exploring) scene_.Leave();
    else {
        const bool flat_after_failure = scene_.FellBack();
        pair = scene_.Follow(scene, std::move(kept), ports_.ask);
        if (!flat_after_failure && scene_.FellBack()) {
            ++scene_failed_;
            if (ports_.log) ports_.log("VR: scene stereo failed; showing the native screen until exploration returns");
        }
    }
    const bool first = out.body->head_taken();
    using StartStep = core::StereoStartup::Step;
    const auto note = [&](StartStep step) {
        const auto line = startup_.Once(step);
        if (!line.empty() && ports_.log) ports_.log(std::string(line));
    };
    if (exploring && first && !pairs_ && !eyes_after_) {
        note(StartStep::Tracked);
        if (Has(pair, "\"requested\": true")) {
            note(StartStep::Requested);
            if (Has(pair, "\"pair_phase\": \"acquired\"")) note(StartStep::Acquired);
            if (Has(pair, "\"pair_phase\": \"submitted\"")) note(StartStep::Submitted);
        } else if (attempt == RoomReturn::Attempt::Sampling || sampled || resample) note(StartStep::Sampling);
    }
    bool changed = false; std::string ended;
    {
        const std::lock_guard lock(report_);
        changed = first_person_ != first;
        first_person_ = first;
        pair_ = pair.empty() ? "waiting for exploration in first person" : core::JsonString(pair, "why");
        ended = pair_end_.Observe(pair);
    }
    bool stopped = false;
    if (WatchReturn({out.shown.flat, {}, released, resting, exploring && first, out.panel->GivenAt()}, now, stopped) && !first)
        out.body->Return(now);
    // Keep ordinary menus, slow loads, fades, the panel and a sleeping headset out of the diagnosis.
    using View = StereoWatch::View;
    auto view = View::Inactive;
    if (out.exploring && first && out.session->running() && out.controllers.focused && !panel_open_ &&
        out.shown.light == 1 && !Has(pair, "\"restoring\": true")) {
        if (out.shown.flat && state_ == State::Screen) view = View::Flat;
        if (!out.shown.flat && state_ == State::Eyes) view = View::Stereo;
    }
    const auto pictures = view == View::Flat ? Pictures() : 0;
    const auto event = stereo_watch_.Follow(now, view, pictures, block,
                                            block.empty() ? 0 : StereoWatch::Sample(pair), stopped);
    if (!event.empty() && ports_.log) ports_.log(event);
    if (view == View::Flat && !pairs_ && !eyes_after_ && !stopped && ports_.showing(now) == Drawn::Flat) {
        const auto id = core::JsonString(pair, "cold_run");
        if (first_pair_.Retry(id, pictures, now)) {
            const auto retry = ports_.ask("view pair retry " + id);
            if (Has(retry, "\"ok\": true")) note(StartStep::Retry);
        }
    } else first_pair_.Pause();
    if (!ended.empty() && ports_.log) ports_.log("VR: pair ended: " + ended);
    if (changed) SayFirstPerson(first, exploring);
}
