"""Check the first projection with the real renderer after restarting VR on a named scene."""

FIELDS = ("state", "first_person", "frames", "pairs", "stereo_unique", "stereo_reused", "flat_or_fading",
          "xr_failures", "invalid_projection", "display_period_ns", "eye_width", "eye_height",
          "separation_mm", "own_frames", "frame_generation", "sample_tick_ms")


def run(stage):
    if stage.context.get("scene") != "slope-2":
        stage.broken("use the named on-foot slope-2 copy")
    before = stage.ask("vr", "status")
    previous = round(1e9 / (before.get("display_period_ns") or 1))
    if not 60 <= previous <= 144:
        stage.unknown("cannot restore the initial display clock")
    rows, start = [], stage.clock()
    stage.note(observations=rows, previous_hz=previous)
    stage.context["restore_private_scene"] = True

    def read(phase):
        status = stage.ask("vr", "status")
        rows.append(dict(phase=phase, t=round(stage.clock() - start, 4), **{key: status.get(key) for key in FIELDS}))
        return status

    def at_72(status):
        return abs((status.get("display_period_ns") or 0) * 72 - 1e9) < 1e7

    def world(status):
        return status["state"] == "eyes" and status["first_person"] is True

    def submitted(phase, since=0):
        status = read(phase)
        return world(status) and status["pairs"] > 0 and status["stereo_unique"] > since and status

    def observe(phase, seconds):
        first = read(phase)
        end = stage.clock() + seconds
        while True:
            stage.pause(.25)
            last = read(phase)
            stage.expect(world(last) and last["flat_or_fading"] == first["flat_or_fading"], f"{phase}: first person stays stereo")
            stage.expect(last["xr_failures"] == last["invalid_projection"] == 0, f"{phase}: valid projection and no XR failures")
            stage.expect(at_72(last), f"{phase}: the simulator stays at 72 Hz")
            if stage.clock() >= end:
                break
        stage.expect(last["stereo_unique"] > first["stereo_unique"] and last["pairs"] > first["pairs"],
                     f"{phase}: the game renders and submits new pairs")

    def restart(phase):
        stage.ask("vr", "off", patience=30)
        stage.until("VR off", lambda: stage.ask("vr", "status")["state"] == "off", 10)
        stage.pause(.75)
        began = stage.clock()
        stage.ask("vr", "on")
        # A new simulator session may start at 90 Hz, including after a previous 72 Hz visit.
        def running():
            status = read(phase)
            return status["state"] in ("screen", "eyes") and status["display_period_ns"] > 0 and status

        first = stage.until("simulator display clock", running, 8)
        if first["pairs"] or first["stereo_unique"]:
            stage.unknown("the first pair preceded the requested display clock")
        stage.sim("refresh 72")
        confirmed = stage.until("72 Hz display", lambda: (s := read(phase)) and at_72(s) and s, 1)
        if confirmed["pairs"] or confirmed["stereo_unique"]:
            stage.unknown("cannot confirm 72 Hz before the first pair")
        stereo = stage.until("first new stereo projection", lambda: submitted(phase), 25)
        stage.note(**{f"{phase}_seconds": round(stage.clock() - began, 4)})
        stage.expect(at_72(stereo), "first stereo projection at 72 Hz")
        stage.pause(.8)

    try:
        restart("opening")
        stage.look("ahead")
        observe("on_foot", 15)
        stage.head(yaw=15)
        stage.look("turn", moved="ahead")
        stage.head()
        stage.press("menu")
        stage.until("mod panel open", lambda: stage.ask("panel").get("open"), 4)
        try:
            stage.head(yaw=-8)
            observe("panel", 15)
            stage.expect(stage.ask("panel").get("open"), "the panel stayed open")
        finally:
            stage.ask("panel", "close")
            stage.head()
        stage.pause(.8)
        stage.game_menu()
        stage.until("game menu on a screen", lambda: read("menu")["state"] == "screen", 10)
        stage.pause(1.7)
        last = read("menu")["stereo_unique"]
        began = stage.clock()
        stage.press("menu")
        stage.until("new stereo after the menu", lambda: submitted("return", last), 15)
        stage.note(return_seconds=round(stage.clock() - began, 4))
        stage.pause(1)
        stage.look("resumed")
        observe("after_menu", 6)
        restart("reopened")
        observe("after_restart", 6)
        stage.look("second")
    finally:
        stage.sim(f"refresh {previous}")
        stage.neutral()
