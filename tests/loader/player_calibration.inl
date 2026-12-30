// Launch, cancel and decide a GeForce comparison with a private profile and a synthetic clock.
void Calibration(player::Files files) {
    const auto root = files.home.parent_path();
    files.home = root / "Calibration";
    files.game = steam_game = root / "Calibration game";
    files.saves = documents = root / "Calibration saves";
    fresh = false;
    player::Create(files.home);
    player::Create(files.game);
    fs::create_directories((files.saves / kManual).parent_path());
    Save(files.saves / kManual, "ready");
    Save(files.game / files.executable, "abc");
    files.payload = "the package";
    Save(files.game / files.proxy, files.payload);
    const auto profile = files.home / "fit.json", result = files.home / "player-measure-result.json";
    core::Fit fit;
    fit.Player().picture = 2;
    fit.Set(core::FitKey::OwnRenderScale, 90);
    fit.Set(core::FitKey::RenderScale, 85);
    fit.Set(core::FitKey::SmoothTurn, 105);
    fit.SetArmReach({{68, 75}});
    Save(profile, fit.Json());
    const auto initial = Read(profile);
    const player::Card card{"NVIDIA GeForce test fixture", 16000, true, false};
    std::uint64_t now = 36'000;
    bool running = false;
    files.running = [&] { return running; };
    player::App app(files, card, [&] { return now; });
    const auto start = [&] {
        return R"({"action":"measure","game_revision":"0","page":"abababababababababababababababab","revision":")" +
               player::Revision(profile) + R"("})";
    };
    const auto reply = [&](const std::string& command, const std::string& id) {
        return R"({"action":"measure-)" + command + R"(","id":")" + id + R"(","revision":")" + player::Revision(profile) + R"("})";
    };
    const auto offer = [&](player::App& instance) {
        const auto state = Ask(instance, kState);
        const auto& advice = Field(state, "advice");
        return Field(advice, "state").text == "ready" ? Field(advice, "id").text : std::string{};
    };
    simulator = true;
    Ask(app, start(), "measure-simulator");
    Require(Field(Ask(app, kState), "measure_simulator").yes && !fs::exists(files.home / "backups"),
            "simulators cannot arm a calibration in the Player");
    simulator = false;
    const auto arm = [&] {
        const auto issued = std::to_string(now);
        Require(Field(Ask(app, start()), "opening").yes, "launch for an explicit calibration");
        ds2vr::CancelPlayerMeasure(files.home);  // fixture will supply the completed report in place of the host
        now += 180'000;
        return issued;
    };
    const auto completed = [](const std::string& issued, int scale, bool triple = false) {
        return R"({"phase": "complete","seconds":170,"why":"","simulator":false,"result":{"issued":")" + issued +
            R"(","picture":"one_eye","base_scale":90,"comparable":true,"low_pairs":34,"high_pairs":30,"hz":)" +
            (triple ? "72" : "90") + R"(,"scale":)" + std::to_string(scale) + R"(,"triple72":)" + (triple ? "true" : "false") + "}}";
    };
    Save(result, completed("999", 100));
    Require(offer(app).empty(), "a copied result cannot arm an offer");
    const auto issued = arm();
    for (const auto& invalid : {completed("999", 100), completed(issued, 95), completed(issued, 0),
                               completed(issued, 100, true), std::string(R"({"phase": "stopped","why":"sample-gap"})")}) {
        Save(result, invalid);
        Require(offer(app).empty() && Read(profile) == initial, "old, incomplete or impossible advice is ignored");
    }
    auto simulated = completed(issued, 100);
    simulated.replace(simulated.find("false"), 5, "true");
    Save(result, simulated);
    Require(offer(app).empty(), "simulated results cannot change a real profile");
    Save(result, completed(issued, 100));
    const auto id = offer(app);
    Require(!id.empty(), "an eligible completed result needs a decision");
    player::App reopened(files, card, [&] { return now; });
    Require(offer(reopened) == id, "the decision can wait until the launcher is reopened");
    player::App different(files, {"NVIDIA GeForce another", 12000, true, false}, [&] { return now; });
    Require(offer(different).empty(), "a different card cannot use a previous measurement");
    const auto old_apply = reply("apply", id);
    running = true;
    Ask(app, old_apply, "running");
    running = false;
    fit.Set(core::FitKey::OwnRenderScale, 95);
    Save(profile, fit.Json());
    Ask(app, old_apply, "changedfit");
    Require(offer(app).empty(), "a changed render scale invalidates advice");
    Save(profile, initial);
    Save(result, completed(issued, 80));
    Ask(app, old_apply, "measure-stale");
    const auto fresh_id = offer(app);
    Ask(app, reply("keep", fresh_id));
    Require(offer(reopened).empty() && Read(profile) == initial, "declining is persistent without rewriting settings");
    Ask(reopened, reply("apply", fresh_id), "measure-stale");
    Save(result, completed(arm(), 100));
    const auto applied = Ask(app, reply("apply", offer(app)));
    Require(Field(applied, "own_scale").number == 100 && Field(applied, "other_scale").number == 85 &&
            Field(applied, "picture").number == 2 && offer(reopened).empty(), "only the suggested native scale changes");
    const auto saved = core::Fit::FromJson(Read(profile));
    Require(saved && saved->arm_reach() == fit.arm_reach(), "desktop picture calibration preserves the reach measured in VR");
    Save(profile, initial);
    Save(result, completed(arm(), 80, true));
    Ask(app, reply("apply", offer(app)));
    fit.Set(core::FitKey::OwnRenderScale, 80);
    fit.Player().triple72 = true;
    Require(Read(profile) == fit.Json(), "a 72 Hz suggestion changes only its opt-in multiplier and native scale");

    const auto pulse = R"({"action":"measure-pulse","page":"abababababababababababababababab"})";
    const auto busy = R"({"action":"busy"})";
    const auto late = now;
    const auto before = launches;
    Ask(app, start());
    for (now += 5'000; now < late + 120'000; now += 5'000) Ask(app, pulse);
    now = late + 119'999;
    Require(Field(Field(Ask(app, busy), "measure"), "phase").text == "queued", "one millisecond remains for a host to claim");
    ++now;
    const auto timed_out = Ask(app, kState);
    Require(Field(timed_out, "launch_timeout").yes && Field(Field(timed_out, "measure"), "why").text == "launch-timeout",
            "the Steam handoff and the unclaimed measurement expire together");
    Ask(app, pulse, "measure-ended");
    ++now;
    running = true;
    observed_image = files.game / files.executable;
    for (auto* instance : {&app, &reopened}) {
        const auto check = Ask(*instance, busy);
        const auto& stopped = Field(check, "measure");
        Require(Field(check, "game_detected").yes && Field(stopped, "phase").text == "stopped" &&
                Field(stopped, "why").text == "launch-timeout" && offer(*instance).empty(),
                "a late DS2 process cannot revive an expired request, even in another launcher");
    }
    running = false;
    observed_image.clear();
    Require(launches == before + 1 && Read(profile) == fit.Json(), "no automatic retry, suggestion or profile write");
    const auto again = Ask(app, start());
    Require(Field(Field(again, "measure"), "phase").text == "queued" && launches == before + 2 &&
            !ds2vr::UpdatePlayerMeasure(files.home, late, now, true), "a new request does not inherit an old page's authority");
    Ask(app, pulse);
    const auto cancel = R"({"action":"measure-cancel","page":"abababababababababababababababab"})";
    const auto request = files.home / "player-measure-request.txt";
    const auto held = CreateFileW(request.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(held != INVALID_HANDLE_VALUE, "fixture holds the queued request against deletion");
    const auto blocked = app.Action(cancel);
    CloseHandle(held);
    Require(core::JsonString(blocked, "error") == "measure-cancel-failed" &&
            Field(Field(Ask(app, busy), "measure"), "phase").text == "queued",
            "no successful cancellation while the handoff is still armed");
    Ask(app, pulse);
    const auto cancelled = Ask(app, cancel);
    Require(Field(Field(cancelled, "measure"), "why").text == "cancelled" && !fs::exists(request) &&
            Read(profile) == fit.Json(), "the owner can confirm cancellation after the obstruction is gone");

    now += 120'000;
    Ask(app, start());
    running = true;
    observed_image = files.game / files.executable;
    Require(Field(Ask(app, busy), "game_detected").yes, "DS2 appears before the host has claimed its measurement");
    running = false;
    observed_image.clear();
    now += 5'000;
    const auto ended = Ask(app, busy);
    Require(Field(ended, "launch_ended").yes && Field(Field(ended, "measure"), "why").text == "game-closed",
            "a short-lived game stops the wait for its measurement");
    Ask(app, pulse, "measure-ended");
    Ask(app, kPlay, "opening");
    running = true;
    observed_image = files.game / files.executable;
    now += 5'000;
    const auto later = Ask(reopened, busy);
    Require(!fs::exists(request) && Field(Field(later, "measure"), "why").text == "game-closed" &&
            launches == before + 3 && Read(profile) == fit.Json(), "a later game cannot start the earlier comparison");
    running = false;
    observed_image.clear();
}
