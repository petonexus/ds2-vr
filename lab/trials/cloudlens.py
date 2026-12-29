PITCH, SPEED = 20, 120  # degrees up, and degrees a second
LENS = "the clouds' first pass sees from"


def switch(stage, on):
    if not stage.ask("set", "clouds.lens", str(on)).get("ok"):
        stage.unknown(f"the mod does not take clouds.lens {on}: what the pictures from here on show is not known")


def trial(stage):
    """The clouds right after a turn of the head by 60 degrees, with `clouds.lens` off, on, on and off.
    Light dots in steps of some eight drawn pixels, in `early` and gone in `late` two seconds after, are the fault. `aside` is the
    same sky with the head 20 degrees on: it must have the same clouds. The pictures are the result: nothing here judges them,
    passed only says that the switch was taken and that its way was gone once. Broken clouds: flock or vehicle. open-ground has high wisps only."""
    log = stage.sim_folder / "profile" / "AppData" / "Local" / "ds2vr" / "ds2vr.log"
    try:
        for visit, on in enumerate((0, 1, 1, 0)):
            switch(stage, on)
            for way, sign in (("right", 1), ("left", -1)):
                name = f"{way}-{on}-{visit}"
                stage.head(yaw=-60 * sign, pitch=PITCH)
                stage.pause(1.5)
                stage.sim(f"head orbit {SPEED * sign} {60000 // SPEED}")
                stage.pause(60 / SPEED)
                stage.picture(f"{name}-early", full=True)
                stage.pause(2)
                stage.picture(f"{name}-late", full=True)
            stage.head(yaw=20, pitch=PITCH)
            stage.pause(2)
            stage.picture(f"aside-{on}-{visit}", full=True)
            if on and log.exists():  # not in the tests of the trials
                stage.expect(LENS in log.read_text(encoding="utf-8", errors="replace").rpartition(" is running")[2], f"the log says: {LENS}")
        stage.expect(stage.ask("vr", "status")["state"] == "eyes", "both eyes are still up")
    finally:
        stage.ask("set", "clouds.lens", "0")
        stage.head()
