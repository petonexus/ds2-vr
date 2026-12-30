void FsrStops() {
    core::FsrStop event;
    Require(event.Once(nullptr).empty(), "ordinary headset retries have no terminal reason");
    Require(event.Once("VR stopped. The game's AMD FSR upscaler is unavailable.") == "fsr stopped setup" &&
            event.Once("VR stopped. The game's AMD FSR upscaler is unavailable.").empty(), "log the refusal once before any pair");
    for (const auto* other : {"VR stopped. This graphics card is unsupported.", "VR stopped. The game's graphics card changed.",
            "VR stopped. Could not verify the game's graphics card.", "the headset is connected to another graphics card",
            "VR stopped. Missing AMD FSR images. PrivateName", "FSR refused: failed to restore graphics options"})
        Require(core::FsrStop{}.Once(other).empty(), "a non-Radeon or unrecognized reason must not become an FSR stop");
    const auto check = [](const char* failure, std::string_view code) {
        const auto line = core::FsrStop{}.Once(failure);
        Require(core::FsrStop::Parse(line) == code, "the Player records only the known FSR category");
    };
    check("VR stopped. The headset and game are on different graphics cards.", "adapter");
    check("VR stopped. Could not confirm the original AMD FSR graphics card.", "card_lost");
    check("VR stopped. Desktop graphics settings could not be protected.", "protect");
    Require(core::FsrStop{}.Once("VR stopped. Desktop graphics settings could not be protected.", false) == "fsr stopped second_eye",
            "a failed second eye prevented the graphics guard from being requested");
    Require(core::FsrStop::Parse("fsr stopped second_eye") == "second_eye" &&
            core::FsrStop{}.Once(core::FsrStop::kAdapter, false) == "fsr stopped adapter",
            "missing secondary views explain only a protection failure");
    check("VR stopped. There is too little available video memory for both FSR eyes.", "memory");
    check("VR stopped. The game's AMD FSR profile could not be confirmed.", "setup");
    check("VR stopped. AMD FSR did not deliver matching stereo pairs.", "pairs");
    check("VR stopped. AMD FSR could not complete both eyes. Check ds2vr.log for the reason.", "pairs");
    check("VR stopped. Desktop graphics options could not be restored.", "restore");
    check("VR stopped. AMD FSR context teardown was not confirmed.", "teardown");
}

void History(player::App& app, const fs::path& home) {
    FsrStops();
    constexpr std::string_view stamp = "[2026-12-27 00:02:03.004] ";
    const auto log = [&](const char* file, std::initializer_list<std::string_view> lines) {
        std::string text;
        for (const auto line : lines) {
            text += stamp;
            text += line;
            text += '\n';
        }
        Save(home / file, text);
    };
    log("ds2vr.1.log", {"display Hz 90", "tracked controllers 2", "eye resolution 1280 1440 1024 1152",
        "VR: controller inputs 32767", "stereo issue start dynamic 4050"});
    log("ds2vr.log", {"VR is waiting"});
    const auto latest = Ask(app, kState);
    Require(Field(latest, "stereo_issue").IsNull(), "a new session cannot inherit a stereo problem");
    Require(!Field(latest, "last_native_input").yes, "no startup confirmation in a new session");
    log("ds2vr.log", {"VR: stereo input native extra", "VR: showing stereo"});
    Require(!Field(Ask(app, kState), "last_native_input").yes, "stereo alone does not prove native input");
    log("ds2vr.log", {"VR: stereo input native", "VR: showing stereo"});
    Require(Field(Ask(app, kState), "last_native_input").yes, "confirmed native stereo input");
    log("ds2vr.log", {"VR: stereo input native", "VR: stereo input reduced"});
    Require(!Field(Ask(app, kState), "last_native_input").yes, "a reduced source supersedes native input");
    log("ds2vr.log", {"VR is screen", "VR: first person ready", "VR: panel opened", "VR is off",
        "stereo issue start dynamic 99999999", "stereo issue return sample 5000 extra", "stereo issue start unknown 4500",
        "stereo issue start profile -1", "stereo issue start profile 0", "stereo recovered"});
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "short logs and invalid events are inconclusive");
    Save(home / "ds2vr.log", std::string(stamp) + "stereo issue start pico_scale 4100");
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "a partial write cannot trigger a diagnosis");
    log("ds2vr.log", {"stereo issue start pico_scale 4100"});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "pico_scale",
            "PICO scale is distinct from dynamic resolution");
    log("ds2vr.log", {"stereo issue start input_scale 4150", "stereo issue start input_scale 4250 extra", "stereo recovered"});
    const auto inputScale = Field(Ask(app, kState), "stereo_issue");
    Require(Field(inputScale, "reason").text == "input_scale" && Field(inputScale, "ms").number == 4150 &&
            Field(inputScale, "recovered").yes, "the Player keeps only a confirmed input scale issue and its recovery");
    log("ds2vr.log", {"stereo issue start dynamic 4050", "stereo issue start sample 4500 private", "VR is screen", "VR is off"});
    const auto issue = Field(Ask(app, kState), "stereo_issue");
    Require(Field(issue, "reason").text == "dynamic" && Field(issue, "phase").text == "start" &&
            Field(issue, "ms").number == 4050 && !Field(issue, "recovered").yes, "retain a refusal across menu and exit");
    log("ds2vr.log", {"stereo issue return stalled 2000", "stereo recovered"});
    const auto back = Field(Ask(app, kState), "stereo_issue");
    Require(Field(back, "reason").text == "stalled" && Field(back, "phase").text == "return" &&
            Field(back, "recovered").yes, "record recovery with the original reason");
    log("ds2vr.log", {"the second eye could not be prepared: VR shows the game on a screen",
        "stereo issue start waiting 10000"});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "second_eye",
            "an explicit second-eye failure wins over a later generic wait");
    constexpr std::string_view shared = "both eyes share one DLSS: the game's picture has no room for an eye";
    log("ds2vr.log", {"both eyes share one DLSS: the game's picture has no room for an eye extra",
        "both eyes share one DLSS: DLSS came without its pictures", "stereo issue start shared_dlss 4050"});
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "only the exact shared DLSS event is recognized");
    log("ds2vr.log", {shared, "VR: showing stereo", "VR is eyes", "stereo recovered"});
    const auto image = Field(Ask(app, kState), "stereo_issue");
    Require(Field(image, "reason").text == "shared_dlss" && Field(image, "phase").text == "image" &&
            Field(image, "ms").number == 0 && !Field(image, "recovered").yes,
            "a stereo submission does not prove that separate DLSS processing resumed");
    log("ds2vr.log", {"the second eye could not be prepared: VR shows the game on a screen", shared});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "second_eye",
            "a missing second eye takes priority over a shared DLSS warning");
    log("ds2vr.log", {shared, "stereo issue return stalled 2000", shared});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "stalled",
            "a pending stereo failure takes priority in either order");
    log("ds2vr.log", {"stereo issue return stalled 2000", shared, "stereo recovered"});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "shared_dlss",
            "the image warning remains relevant after stereo returns");
    log("ds2vr.log", {"VR is failed: runtime unavailable", "FSR refused: memory or context settings",
        "FSR refused: failed to restore graphics options", "fsr stopped", "fsr stopped setup private",
        "fsr stopped other", "stereo issue start memory 4100", "VR is eyes"});
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "runtime errors and development logs are not Player refusals");
    Save(home / "ds2vr.log", std::string(stamp) + "fsr stopped memory");
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "wait for a complete refusal line");
    log("ds2vr.log", {"fsr stopped memory"});
    const auto stopped = Field(Ask(app, kState), "stereo_issue");
    Require(Field(stopped, "phase").text == "fsr" && Field(stopped, "reason").text == "memory" &&
            Field(stopped, "ms").number == 0 && !Field(stopped, "recovered").yes, "a refusal can precede the first pair");
    log("ds2vr.log", {"stereo issue start waiting 6100", "stereo recovered", shared, "stereo issue return stalled 4000",
        "fsr stopped restore", "stereo recovered", shared, "fsr stopped setup", "stereo issue start waiting 8000", "VR is off"});
    const auto final_stop = Field(Ask(app, kState), "stereo_issue");
    Require(Field(final_stop, "reason").text == "restore" && !Field(final_stop, "recovered").yes,
            "first permanent refusal supersedes delays, recovery and image warnings for this session");
    Require(Field(latest, "session_recorded").yes && Field(latest, "hz").number == 0 && Field(latest, "controllers").number == -1 &&
            Field(latest, "control_inputs").number == -1 && Field(latest, "eye_width").number == 0 && Field(latest, "drawn_height").number == 0,
            "a newer session with no measured rate never inherits an older rate or controllers");
    log("ds2vr.log", {"display Hz 80", "display Hz 90other", "tracked controllers 1", "tracked controllers 3",
        "VR: controller inputs 8190", "VR: controller inputs 65536", "VR: controller inputs 5bad",
        "eye resolution 1280 1440 1024 1152", "eye resolution 1792 2016 1434 1613",
        "eye resolution 1 2 3 4bad", "eye resolution 1 2 3", "eye resolution 1 -2 3 4", "eye resolution 1 2 3 0"});
    const auto measured = Ask(app, kState);
    Require(Field(measured, "stereo_issue").IsNull(), "no image warning carries over to a new session");
    Require(Field(measured, "hz").number == 80 && Field(measured, "controllers").number == 1 && Field(measured, "control_inputs").number == 8190,
            "latest recorded headset data excludes an unavailable Menu");
    Require(Field(measured, "eye_width").number == 1792 && Field(measured, "eye_height").number == 2016 &&
            Field(measured, "drawn_width").number == 1434 && Field(measured, "drawn_height").number == 1613,
            "the latest complete measurement keeps per-eye output and actual drawing size separate");
    const auto ceiling = [&] { return Field(Ask(app, kState), "last_pico_limit").number; };
    Require(ceiling() == 0, "old measurements give no evidence of a ceiling");
    log("ds2vr.log", {"eye resolution 1792 2016 1072 1208", "eye resolution 1792 2016 1072 1208 PICO 60",
        "eye resolution 1280 1440 768 864 PICO 60 extra", "eye resolution 1280 1440 768 864 PICO 55"});
    const auto limited = Ask(app, kState);
    Require(Field(limited, "last_pico_limit").number == 60 && Field(limited, "drawn_width").number == 1072,
            "an explicit ceiling is tied to its complete measurement");
    log("ds2vr.log", {"eye resolution 1792 2016 1072 1208 PICO 60", "eye resolution 1792 2016 1072 1208"});
    Require(ceiling() == 0, "a manual 60 percent at the same size clears the previous ceiling");
    log("ds2vr.log", {"eye resolution 1792 2016 1432 1616 PICO 60"});
    Require(ceiling() == 0, "ignore a ceiling that conflicts with the dimensions");
    Save(home / "ds2vr.log", std::string(stamp) + "eye resolution 1792 2016 1072 1208 PICO 60");
    Require(ceiling() == 0, "do not consume an incomplete line from the live log");
}
