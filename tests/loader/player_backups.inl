// Save snapshots and the last checks before installing or handing the game to Steam.
void Safeguards(player::Files files) {
    const auto root = files.home.parent_path();
    const auto proxy = files.game / files.proxy;
    files.saves = root / "Example saves";
    documents = files.saves;
    fs::create_directories(files.saves / "100");
    files.home = root / "Metadata";
    player::Create(files.home);
    Save(files.saves / "Example saves.log", "startup");
    Save(files.saves / "100/steam_autocloud.vdf", "local Cloud marker");
    Save(files.saves / "README.txt", "auxiliary file");
    Save(files.saves / "desktop.ini", "ordinary system file");
    fs::create_directories(files.saves / "12345678901234567/download");
    Save(files.saves / "12345678901234567/download/upprm--1-1", "local data");
    std::string failures;
    const auto check = [&](bool ok, const char* note) { if (!ok) failures += std::string("\n") + note; };
    const auto refused = [](player::App& app, const char* action, const char* why) {
        std::string error;
        const auto result = core::ReadJson(app.Action(action), error);
        const auto* reason = result ? result->Find("error") : nullptr;
        return reason && reason->text == why && !Field(*result, "ok").yes;
    };
    const auto flag = [](const core::JsonValue& result, const char* key) {
        const auto* value = result.Find(key);
        return value && value->IsBool() && value->yes;
    };
    player::App metadata(files, {});
    fresh = false;
    check(!flag(Ask(metadata, kState), "saves") && refused(metadata, kInstall, "saves-unverified") && !fs::exists(proxy),
          "ordinary files and local metadata cannot stand in for missing progress");
    fresh = true;
    for (const auto& path : {files.saves / "manualsave3.dat", files.saves / "12345678901234567/autosave-bad.dat",
                            files.saves / kManual, files.saves / "12345678901234567/other.dat"}) {
        Save(path, path == files.saves / kManual ? "" : "fixture");
        const auto state = Ask(metadata, kState);
        check(!flag(state, "saves") && flag(state, "unverified_saves") &&
              refused(metadata, kInstall, "saves-unverified") && refused(metadata, kPlay, "saves-unverified") && !fs::exists(proxy),
              "unrecognised slot data prevents declaring a first installation");
        fs::remove(path);
    }
    const auto installed = Ask(metadata, kInstall);
    const auto copy = fs::directory_iterator(files.home / "backups")->path();
    check(flag(installed, "metadata_only") && flag(installed, "backed_up") && Read(copy / "Example saves.log") == "startup" &&
          Read(copy / "100/steam_autocloud.vdf") == "local Cloud marker" && Read(copy / "README.txt") == "auxiliary file" &&
          Read(copy / "desktop.ini") == "ordinary system file", "back up auxiliary files without claiming saved progress");
    auto calls = launches;
    check(flag(Ask(metadata, kPlay), "metadata_only") && launches == calls + 1, "a fresh install can launch with only metadata");
    player::ForgetLaunch(files.home);
    fresh = false;
    calls = launches;
    check(refused(metadata, kPlay, "saves-unverified") && launches == calls, "missing progress after earlier play blocks Steam");
    player::ForgetLaunch(files.home);
    const auto slot = files.saves / kManual;
    Save(slot, "one");
    const auto second = (files.saves / kCheckpoint).parent_path();
    fs::create_directory(second);
    check(flag(Ask(metadata, kState), "mixed_profiles"), "an empty second profile cannot borrow progress from another profile");
    Save(second / "game_settings.cfg", "other settings");
    Save(slot.parent_path() / "autosave2.dat", "another slot for the first profile");
    const auto mixed = Ask(metadata, kState);
    check(flag(mixed, "saves") && flag(mixed, "mixed_profiles") && !flag(mixed, "unverified_saves"),
          "two slots in the same profile still leave the old metadata-only profile without progress");
    calls = launches;
    const auto opening = Ask(metadata, kPlay);
    check(launches == calls + 1 && flag(opening, "backed_up") && flag(opening, "mixed_profiles"),
          "a second profile without progress warns without blocking a legitimate launch");
    player::ForgetLaunch(files.home);
    Save(files.saves / kCheckpoint, "");
    check(flag(Ask(metadata, kState), "mixed_profiles"), "a zero-length save is not proof of progress");
    Save(files.saves / kCheckpoint, "two");
    check(!flag(Ask(metadata, kState), "mixed_profiles"), "both profiles now have progress");
    fs::remove(files.saves / kCheckpoint);
    calls = launches;
    Require(refused(metadata, R"({"action":"play","game_revision":"0","mixed_profiles_hidden":true})", "mixed-profiles") && launches == calls,
            "a profile lost its last slot before Play, show the warning before asking Steam");
    const auto warned = Ask(metadata, kState);
    Require(flag(warned, "mixed_profiles") && !flag(warned, "opening"), "the warning leaves the next click available");
    const auto retry = Ask(metadata, R"({"action":"play","game_revision":"0","mixed_profiles_hidden":false})");
    check(launches == calls + 1 && flag(retry, "opening") && flag(retry, "backed_up"),
          "Play after the new warning backs up and opens once");
    player::ForgetLaunch(files.home);
    Save(files.saves / kCheckpoint, "two");
    fs::remove(slot.parent_path() / "autosave2.dat");
    fs::remove(slot);
    check(flag(Ask(metadata, kState), "mixed_profiles"), "the profile without progress can sort first");
    Save(slot, "one");
    // A legacy profile on a different GPU keeps stereo, both scales and its stored picture preference.
    for (const auto& card : {player::Card{"Radeon", 16384, false, true}, player::Card{"RTX 3080", 10240, true, false}}) {
        for (const int mode : {2, 3}) {
            const auto path = files.home / "fit.json";
            const auto original = R"({"version":4,"player_picture":2,"render_scale_percent":95,"player_frames":)" +
                                  std::to_string(mode) + "}";
            Save(path, original);
            player::App migrated(files, card);
            const auto state = Ask(migrated, kState);
            calls = launches;
            Ask(migrated, kPlay);
            player::ForgetLaunch(files.home);
            check(launches == calls + 1 && !flag(state, "frame_conflict") && flag(state, "legacy_ofxr") &&
                  Field(state, "frames").number == 1 && Field(state, "other_scale").number == 95 &&
                  Field(state, "picture").number == 2 && Read(path) == original,
                  "a legacy profile can play without private generation or an automatic rewrite");
        }
    }
    Ask(metadata, kRemove);
    const auto redirected = root / "Other Documents" / "Example saves";
    fs::create_directories((redirected / kManual).parent_path());
    Save(redirected / kManual, "other progress");
    documents = redirected;
    check(!flag(Ask(metadata, kState), "saves") && refused(metadata, kInstall, "saves-unavailable") && !fs::exists(proxy),
          "a different Documents folder invalidates the old launcher even if both locations have progress");
    if (fs::exists(proxy)) Ask(metadata, kRemove);
    auto reopened = files;
    reopened.saves = player::Documents();
    reopened.home = root / "Reopened after redirect";
    player::Create(reopened.home);
    player::App current(reopened, {});
    const auto result = Ask(current, kInstall);
    auto snapshot = fs::directory_iterator(reopened.home / "backups");
    Require(snapshot != fs::directory_iterator{}, "missing backup after reopening Player");
    const auto latest = snapshot->path();
    Require(++snapshot == fs::directory_iterator{}, "one backup after reopening Player");
    check(flag(result, "backed_up") && latest.extension() != ".partial" && Read(latest / kManual) == "other progress" &&
          !fs::exists(latest / kCheckpoint) && Read(slot) == "one" && Read(redirected / kManual) == "other progress",
          "reopening Player backs up only the current Documents folder and preserves both originals");
    Ask(current, kRemove);
    documents = files.saves;
    for (const bool play : {false, true}) {
        auto moved = files;
        moved.home = root / (play ? "Moved before opening" : "Moved before installing");
        player::Create(moved.home);
        if (play) Save(proxy, files.payload);
        moved.running = [&] {
            const auto copies = moved.home / "backups";
            if (player::Directory(copies)) {
                for (const auto& item : fs::directory_iterator(copies))
                    if (item.path().extension() != ".partial") documents = redirected;
            }
            return false;
        };
        player::App old(moved, {});
        calls = launches;
        check(refused(old, play ? kPlay : kInstall, "saves-unavailable") && documents == redirected &&
              launches == calls && fs::exists(proxy) == play && Read(slot) == "one" && Read(redirected / kManual) == "other progress",
              play ? "moved Documents must block Steam" : "moved Documents must block installation after backup");
        player::ForgetLaunch(moved.home);
        if (fs::exists(proxy)) Ask(old, kRemove);
        documents = files.saves;
    }
    for (const bool play : {false, true}) {
        files.home = root / (play ? "Changed before opening" : "Changed before installing");
        player::Create(files.home);
        if (play) Save(proxy, files.payload);
        const auto when = fs::last_write_time(slot);
        bool changed = false;
        files.running = [&] {
            const auto copies = files.home / "backups";
            if (!changed && player::Directory(copies)) {
                for (const auto& item : fs::directory_iterator(copies)) {
                    if (item.path().extension() == ".partial") continue;
                    changed = true;
                    if (play) Save(files.saves / "12345678901234567/autosave2.dat", "new");
                    else {
                        Save(slot, "two");
                        fs::last_write_time(slot, when);
                    }
                    break;
                }
            }
            return false;
        };
        player::App sync(files, {});
        calls = launches;
        check(refused(sync, play ? kPlay : kInstall, "changed") && changed && calls == launches && fs::exists(proxy) == play,
              play ? "new save after verification must block Steam" : "changed bytes with the same time must block installation");
    }
    Require(failures.empty(), "launcher safeguards" + failures);
}

void Handoff(player::Files files) {
    const auto root = files.home.parent_path();
    files.home = root / "Delivery settings";
    files.game = root / "Delivery game";
    files.saves = root / "Delivery saves";
    documents = files.saves;
    player::Create(files.home);
    player::Create(files.game);
    fs::create_directories((files.saves / kManual).parent_path());
    Save(files.saves / kManual, "untouched");
    const auto proxy = files.game / files.proxy, exe = files.game / files.executable;
    Save(exe, "abc");
    files.payload = "current build";
    constexpr auto present = player::SaveData::Present;
    const auto replace = [&](const fs::path& path) {
        const auto other = files.home / "incoming";
        Save(other, "different build");
        if (MoveFileExW(other.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        const auto error = GetLastError();
        fs::remove(other);
        Require(error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED, "the verified file is in use");
        return false;
    };
    bool checked = false, replaced = false, launched = false, opened_other = false;
    files.Install(present, [&] {
        for (const auto& file : fs::directory_iterator(files.game)) {
            if (file.path().extension() != ".partial") continue;
            checked = true;
            replaced = replace(file.path());
            break;
        }
    });
    const bool installed_ours = checked && !replaced && Read(proxy) == files.payload;
    if (!installed_ours) Save(proxy, files.payload);
    files.Play(present, [&] { replaced = replace(proxy); }, [&] {
        launched = true;
        opened_other = replaced || Read(proxy) != files.payload;
    });
    Require(installed_ours && launched && !opened_other, "a different DLL entered the verified install or Steam handoff");
    const auto protect_game = [&] { Require(!replace(exe), "the executable stays verified through the handoff"); };
    files.Play(present, protect_game, protect_game);
    files.Remove();
    const auto clean = [&] {
        for (const auto& item : fs::directory_iterator(files.game))
            Require(item.path() == exe || item.path() == proxy, "no installer residue in the game directory");
    };
    bool refused = false;
    try {
        files.Install(present, [&] { Save(proxy, "another mod"); });
    } catch (const std::runtime_error& e) {
        refused = std::string_view(e.what()) == "occupied";
    }
    Require(refused && Read(proxy) == "another mod", "a late collision cannot replace another mod");
    clean();
    fs::remove(proxy);
    files.Install(present, protect_game);
    auto next = files;
    next.payload = "newer package";  // All three have the same size. A failed byte comparison must rewind for hashing.
    Require(next.State().kind == player::Installed::Other, "an unlisted predecessor stays protected");
    const ds2vr::Build earlier[] = {
        {"first", 13, "779dc47aba84c6adaed5ca7dc23445e0faa83ebf22b52f34708a5c5c32e114d7"},
        {"second", 13, "b3ceccd4312910664adbe08539975ae132d33d41839352288f3c5a4ac2998807"},
    };
    next.previous = earlier;
    bool running = false;
    next.running = [&] { return running; };
    player::App updater(next, {});
    const auto recognized = Ask(updater, kState);
    Require(Field(recognized, "installed").number == 3 && Field(recognized, "previous_build").text == "first",
            "identify a verified previous build without the old launcher");
    constexpr auto remove_first = R"({"action":"remove","game_revision":"0","confirm":true,"previous_build":"first"})";
    Ask(updater, kRemove, "foreign");
    Ask(updater, R"({"action":"remove","game_revision":"0","previous_build":"first"})", "choice");
    Ask(updater, R"({"action":"remove","game_revision":"0","confirm":true,"previous_build":1})", "choice");
    running = true;
    Ask(updater, remove_first, "running");
    running = false;
    bool blocked = false;
    try {
        next.Play(present, [] {}, [] { Require(false, "never start Steam with a previous package"); });
    } catch (const std::runtime_error& e) { blocked = std::string_view(e.what()) == "foreign"; }
    Require(blocked && Read(proxy) == files.payload, "recognition permits only confirmed removal");
    const auto alias = files.home / "linked";
    fs::create_hard_link(proxy, alias);
    Require(next.State().kind == player::Installed::Other, "a linked DLL cannot be removed");
    Ask(updater, remove_first, "foreign");
    fs::remove(alias);
    for (const std::string_view replacement : {"current builD", "other payload", "newer package"}) {
        Save(proxy, replacement);
        Ask(updater, remove_first, "foreign");
        Require(Read(proxy) == replacement, "confirmation does not carry over to a different DLL");
    }
    Save(proxy, files.payload);
    const auto profile = files.home / "fit.json";
    Save(profile, "{}");
    const auto retained = files.home / "backups" / "existing";
    Save(retained, "backup");
    Save(exe, "game update");
    const auto removed = Ask(updater, remove_first);
    Require(!fs::exists(proxy) && Field(removed, "installed").number == 0 && Field(removed, "previous_build").text.empty() &&
            Read(retained) == "backup" && Read(profile) == "{}" && Read(exe) == "game update",
            "remove a recognized build after a game update without changing the profile or backups");
    Save(exe, "abc");
    next.Install(present, [] {});
    Require(next.State().kind == player::Installed::Ours && files.State().kind == player::Installed::Other,
            "the new launcher installs after removal, the old one cannot remove a future build");
    Ask(updater, kRemove);
    clean();
    Require(!fs::exists(proxy) && Read(exe) == "abc" && Read(files.saves / kManual) == "untouched",
            "upgrade followed by removal leaves the game and save alone");
}

void CachedGame(player::Files files) {
    const auto primary = files.game;
    const auto root = files.home.parent_path();
    files.home = root / "Cached path";
    player::Create(files.home);
    files.game.clear();  // the packaged launcher starts without a forced game folder
    const auto cache = files.home / "game-path.txt";
    const auto inspect = [&](bool recovered) {
        player::App app(files, {});
        const auto state = Ask(app, kState);
        Require(Field(state, "registered").yes && Field(state, "game").text == ds2vr::Utf8(primary.wstring()) &&
                Field(state, "path_recovered").yes == recovered, "recover the registered Steam location without trusting bad cache data");
    };
    inspect(false);
    for (const auto& bad : {std::string("..\\not a game"), std::string(33000, 'x'), std::string("a\0b", 3),
                            ds2vr::Utf8((root / "Missing old library").wstring())}) {
        Save(cache, bad);
        inspect(true);
        Require(Read(cache) == bad, "a failed lookup does not rewrite the player's cache");
    }
    Save(cache, ds2vr::Utf8(primary.wstring()));
    inspect(false);
    const auto held = CreateFileW(cache.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(held != INVALID_HANDLE_VALUE, "hold the fixture's cache against reads");
    inspect(true);
    CloseHandle(held);
    const auto previous = root / "Old library";
    player::Create(previous);
    Save(previous / files.executable, "abc");
    Save(cache, ds2vr::Utf8(previous.wstring()));
    player::App old(files, {});
    const auto state = Ask(old, kState);
    Require(!Field(state, "registered").yes && !Field(state, "path_recovered").yes &&
            Field(state, "game").text == ds2vr::Utf8(previous.wstring()), "keep a real second installation visible for review");
    Ask(old, kInstall, "steam-location");
    Ask(old, kPlay, "steam-location");
    Require(!fs::exists(previous / files.proxy) && !fs::exists(primary / files.proxy) &&
            !fs::exists(files.home / "backups"), "the old path cannot cause an install or backup");

    // A stale game-path.txt can still name a local executable that exists but denies reads.
    // The first state must reach the browser so the player can choose the actual Steam folder.
    const auto with_lock = [&](const fs::path& folder) {
        const auto lock = CreateFileW((folder / files.executable).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        Require(lock != INVALID_HANDLE_VALUE, "hold the fake game against reads");
        const auto reply = old.Action(kState);
        CloseHandle(lock);
        std::string error;
        const auto parsed = core::ReadJson(reply, error);
        Require(parsed && parsed->IsObject(), "launcher reply with a locked game");
        return *parsed;
    };
    const auto blocked = with_lock(previous);
    Require(Field(blocked, "ok").yes && !Field(blocked, "registered").yes && Field(blocked, "version").text.empty() &&
            Field(blocked, "game").text == ds2vr::Utf8(previous.wstring()) && Read(cache) == ds2vr::Utf8(previous.wstring()),
            "an unreadable old executable must not hide Choose folder or change the selection");
    const auto selected = Ask(old, R"({"action":"browse"})");
    Require(Field(selected, "registered").yes && Field(selected, "version").text == "1.0" &&
            Read(cache) == ds2vr::Utf8(primary.wstring()), "only the confirmed Steam folder replaces the old path");
    Ask(old, kInstall, "game-changed");
    const auto current = with_lock(primary);
    Require(!Field(current, "ok").yes &&
            (Field(current, "error").text == "read" || Field(current, "error").text == "path") &&
            !fs::exists(primary / files.proxy) && !fs::exists(files.home / "backups"),
            "keep the read error for the actual Steam installation and reject the old confirmation");
}

void TargetChange(player::Files files) {
    const auto root = files.home.parent_path();
    const auto first = root / "First location", second = root / "Second location";
    files.home = root / "Game locations";
    files.saves = documents = root / "Location saves";
    files.game = chosen = steam_game = first;
    files.payload = "stand-in package";
    const auto before = launches;
    for (const auto& folder : {files.home, first, second}) player::Create(folder);
    for (const auto& folder : {first, second}) Save(folder / files.executable, "abc");
    fs::create_directories((documents / kManual).parent_path());
    Save(documents / kManual, "local data");
    player::App app(files, {"NVIDIA GeForce test fixture", 16000, true, false});
    const auto current = [&](const char* action, std::string revision) {
        return std::string(R"({"action":")") + action + R"(","confirm":true,"game_revision":")" + revision + R"("})";
    };
    const auto original = Field(Ask(app, kState), "game_revision").text;
    chosen = steam_game = second;
    const auto next = Field(Ask(app, R"({"action":"browse"})"), "game_revision").text;
    Require(original != next, "a different valid Steam folder invalidates older tabs");
    Ask(app, R"({"action":"install"})", "game-changed");
    Ask(app, current("install", original), "game-changed");
    Require(!fs::exists(first / files.proxy) && !fs::exists(second / files.proxy) && !fs::exists(files.home / "backups"),
            "a stale install cannot start copying");
    Ask(app, current("install", next));
    for (const auto* name : {"remove", "play", "prepare", "measure"}) Ask(app, current(name, original), "game-changed");
    Require(Read(second / files.proxy) == files.payload && launches == before &&
            std::distance(fs::directory_iterator(files.home / "backups"), fs::directory_iterator{}) == 1,
            "a stale request cannot change the other installation, start Steam or copy saves");
    Ask(app, current("remove", next));
    chosen = steam_game = first;
    const auto back = Field(Ask(app, R"({"action":"browse"})"), "game_revision").text;
    Require(back != next && back != original, "returning to a folder does not revalidate an old confirmation");
    Ask(app, current("install", original), "game-changed");
    Require(!fs::exists(second / files.proxy) && !fs::exists(first / files.proxy) && Read(documents / kManual) == "local data",
            "the confirmed removal acts only on the intended game");
}

void SteamDuringBackup(player::Files files) {
    const auto root = files.home.parent_path();
    files.payload = "current build";
    std::string failures;
    for (const bool metadata : {false, true}) {
        for (const bool play : {false, true}) {
            const auto label = std::string(play ? "play" : "install") + (metadata ? " metadata" : " empty");
            const auto place = root / label;
            player::Create(place);
            files.home = place / "settings";
            files.game = place / "game";
            files.saves = place / "saves";
            player::Create(files.home);
            player::Create(files.game);
            Save(files.game / files.executable, "abc");
            const auto proxy = files.game / files.proxy;
            if (play) Save(proxy, files.payload);
            if (metadata) {
                player::Create(files.saves);
                Save(files.saves / "steam_autocloud.vdf", "metadata only");
            }
            documents = files.saves;
            steam_game = files.game;
            fresh = true;
            const auto before = launches, reads = steam_reads;
            bool changed = false;
            files.running = [&] {
                // The same Steam registration gains play history during the last backup check.
                if (!changed && steam_reads >= reads + 2) {
                    changed = true;
                    fresh = false;
                }
                return false;
            };
            player::App app(files, {});
            std::string error;
            const auto response = core::ReadJson(app.Action(play ? kPlay : kInstall), error);
            const auto* reason = response ? response->Find("error") : nullptr;
            if (!changed || !reason || reason->text != "changed" || Field(*response, "ok").yes ||
                launches != before || player::LaunchState(files.home, GetTickCount64()) != player::LaunchPhase::Idle ||
                fs::exists(proxy) != play || (play && Read(proxy) != files.payload) ||
                (metadata ? Read(files.saves / "steam_autocloud.vdf") != "metadata only" : fs::exists(files.saves)))
                failures += "\n" + label;
            for (const auto& item : fs::directory_iterator(files.game))
                if (item.path().extension() == ".partial") failures += "\ninstaller residue";
        }
    }
    Require(failures.empty(), "Steam play history changed after the initial checks" + failures);
}
