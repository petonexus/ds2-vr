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
    if (exploring != out.exploring) {
        if (exploring) out.body->Return(now);
        else if (released) {
            NoteBoardEntryRelease(now);
            out.release = std::async(std::launch::async, [ask = ports_.ask] { ask("viewpoint off"); });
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
    if (exploring && out.body->head_taken()) {
        pair = Has(kept, "\"ok\": true") && Has(kept, "\"requested\": true") ? std::move(kept) : ports_.ask("view pair");
        if (!Has(pair, "\"requested\": true") && !Has(pair, "\"restoring\": true")) {
            if (Has(pair, "\"state\": \"ready\"")) {
                const auto run = ports_.ask(soon_ || pairs_ ? "view pair run soon" : "view pair run");
                if (Has(run, "no valid sample") || Has(run, "sampled route changed")) ports_.ask("view pair sample");
                pair = run;
            } else {
                ports_.ask("view pair sample");
            }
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
    bool changed = false; std::string ended;
    {
        const std::lock_guard lock(report_);
        changed = first_person_ != first;
        first_person_ = first;
        pair_ = pair.empty() ? "waiting for exploration in first person" : core::JsonString(pair, "why");
        ended = pair_end_.Observe(pair);
    }
    if (WatchReturn({out.shown.flat, {}, released, resting, exploring && first, out.panel->GivenAt()}, now) && !first) out.body->Return(now);
    if (!ended.empty() && ports_.log) ports_.log("VR: pair ended: " + ended);
    if (changed) SayFirstPerson(first, exploring);
}
