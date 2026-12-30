void Ultra(player::Files files) {
    files.home = files.home.parent_path() / "Ultra";
    player::Create(files.home);
    const auto file = files.home / "fit.json";
    bool playing = false;
    files.running = [&] { return playing; };
    player::App app(files, {"NVIDIA GeForce test", 12288, true, false});
    for (const auto& card : std::vector<player::Card>{{"No reading", 0, true}, {"Unsupported", 8192},
                                                     {"Large", 12289, true}, {"Radeon", 8192, false, true}}) {
        player::App probe(files, card);
        Require(Field(Ask(probe, kState), "ultra").yes == card.amd, "auto preset needs a supported card with known capacity");
    }
    const auto first = Ask(app, kState);
    Require(Field(first, "ultra").yes && Field(first, "quad80").yes && Field(first, "triple").yes &&
            Field(first, "preferred_hz").number == 72 && Field(first, "quality").number == 0 &&
            Field(first, "frames").number == 0 && Field(first, "picture").number == 0 &&
            Field(first, "own_scale").number == 80 && Field(first, "graphics").items.size() == 8 && !fs::exists(file),
            "a 12 GiB preview selects Ultra without saving just by looking");
    fresh = true;
    Ask(app, kInstall);
    auto saved = core::Fit::FromJson(Read(file));
    Require(saved && saved->Player().ultra && saved->Player().quad80 && saved->Player().triple72 &&
            saved->Player().graphics == std::array<int, 8>{}, "first install delivers Ultra even before an explicit save");
    Ask(app, kRemove);
    fresh = false;
    const auto command = R"({"action":"save","frames":0,"quality":0,"picture":0,"own_scale":80,"other_scale":80,)"
                         R"("triple":true,"quad80":false,"ultra":true,"revision":")" + player::Revision(file) + R"(","graphics":)";
    for (const auto invalid : {"1", "[]", "[2,1,0,2,1,0,0,3]", "[0,0,1,false,0,0,1,1]", "[0,0,0,0,0,0,0,0,0]"})
        Ask(app, command + invalid + "}", "choice");
    Ask(app, command + "[1,0,0,0,0,0,0,0]}");
    player::App reopened(files, {"NVIDIA GeForce test", 12288, true, false});
    const auto custom = Ask(reopened, kState);
    Require(Field(custom, "graphics").items.front().number == 1 && !Field(custom, "quad80").yes &&
            Field(custom, "triple").yes, "custom textures and separate rate choices survive reopening");
    Save(file, R"({"player_quality":2,"player_picture":1})");
    const auto existing = Ask(reopened, kState);
    Require(!Field(existing, "ultra").yes && Field(existing, "picture").number == 1, "respect a saved profile before Ultra existed");

    constexpr auto busy = R"({"action":"busy"})";
    const auto log = files.home / "ds2vr.log";
    Save(log, "[2026-12-29 09:55:00.000] display Hz 72\n[2026-12-29 09:55:01.000] stereo issue start profile 4000\n");
    Require(Field(Ask(app, kState), "hz").number == 72, "show last reading while idle");
    observed_image = files.game / files.executable;
    playing = true;
    Require(Field(Ask(app, busy), "stereo_issue").IsNull(), "never show a previous game's failure as live");
    Require(Field(Ask(app, busy), "hz").number == 0 && Field(Ask(app, kState), "hz").number == 0,
            "a newly detected game cannot inherit Hz from the previous log");
    Save(log, "[2026-12-29 10:01:00.000] display Hz 72\n");
    Require(Field(Ask(app, busy), "hz").number == 72, "poll the active session");
    Save(log, Read(log) + "[2026-12-29 10:01:30.000] stereo issue start viewport 4000\n");
    Require(Field(Field(Ask(app, busy), "stereo_issue"), "reason").text == "viewport", "poll stereo without a page reload");
    Save(log, Read(log) + "[2026-12-29 10:01:31.000] stereo recovered\n");
    Require(Field(Field(Ask(app, busy), "stereo_issue"), "recovered").yes, "update a live recovery");
    Save(log, Read(log) + "[2026-12-29 10:01:32.000] fsr stopped protect\n[2026-12-29 10:01:33.000] stereo recovered\n");
    const auto refusal = Field(Ask(app, busy), "stereo_issue");
    Require(Field(refusal, "reason").text == "protect" && !Field(refusal, "recovered").yes,
            "poll keeps a permanent FSR stop even after a late recovery");
    Save(log, Read(log) + "[2026-12-29 10:02:00.000] display Hz 90\n");
    Require(Field(Ask(app, busy), "hz").number == 90, "refresh rate changes without a process change");
    Save(log, Read(log) + "[2026-12-29 10:03:00.000] display Hz 0\n");
    Require(Field(Ask(app, busy), "hz").number == 0 && player::LastSession(files.home).hz == 90,
            "disconnect clears only the live rate, preserving the last reading for setup");
    Save(log, Read(log) + "[2026-12-29 10:04:00.000] display Hz 90\n");
    Require(Field(Ask(app, busy), "hz").number == 90, "the same rate can return after a reconnect");
    observed_image.clear();
}
