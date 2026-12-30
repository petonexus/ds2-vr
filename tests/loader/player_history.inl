void History(player::App& app, const fs::path& home) {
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
        "stereo issue start dynamic 4050"});
    log("ds2vr.log", {"VR is waiting"});
    const auto latest = Ask(app, kState);
    Require(Field(latest, "stereo_issue").IsNull(), "a new session cannot inherit a stereo problem");
    log("ds2vr.log", {"VR is screen", "VR: first person ready", "VR: panel opened", "VR is off",
        "stereo issue start dynamic 99999999", "stereo issue return sample 5000 extra", "stereo issue start unknown 4500",
        "stereo issue start profile -1", "stereo issue start profile 0", "stereo recovered"});
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "short logs and invalid events are inconclusive");
    Save(home / "ds2vr.log", std::string(stamp) + "stereo issue start pico_scale 4100");
    Require(Field(Ask(app, kState), "stereo_issue").IsNull(), "a partial write cannot trigger a diagnosis");
    log("ds2vr.log", {"stereo issue start pico_scale 4100"});
    Require(Field(Field(Ask(app, kState), "stereo_issue"), "reason").text == "pico_scale",
            "PICO scale is distinct from dynamic resolution");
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
    Require(Field(latest, "session_recorded").yes && Field(latest, "hz").number == 0 && Field(latest, "controllers").number == -1 &&
            Field(latest, "eye_width").number == 0 && Field(latest, "drawn_height").number == 0,
            "a newer session with no measured rate never inherits an older rate or controllers");
    log("ds2vr.log", {"display Hz 80", "display Hz 90other", "tracked controllers 1", "tracked controllers 3",
        "eye resolution 1280 1440 1024 1152", "eye resolution 1792 2016 1434 1613",
        "eye resolution 1 2 3 4bad", "eye resolution 1 2 3", "eye resolution 1 -2 3 4", "eye resolution 1 2 3 0"});
    const auto measured = Ask(app, kState);
    Require(Field(measured, "stereo_issue").IsNull(), "no image warning carries over to a new session");
    Require(Field(measured, "hz").number == 80 && Field(measured, "controllers").number == 1, "latest recorded headset data");
    Require(Field(measured, "eye_width").number == 1792 && Field(measured, "eye_height").number == 2016 &&
            Field(measured, "drawn_width").number == 1434 && Field(measured, "drawn_height").number == 1613,
            "the latest complete measurement keeps per-eye output and actual drawing size separate");
}
