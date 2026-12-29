from given_gun import drawn, put_back, wheel_of

HEAVY, CLIPS = 140, (0x593AA92A, 0x1E600AD0)  # the heavy machine gun, and what the game shows as one comes off the ground


def last_clip(stage):
    return (stage.ask("vr", "status").get("board_return") or {}).get("last_clip") or {}


def watch(stage, rows, seconds):
    end = stage.clock() + seconds
    while stage.clock() < end:
        vr = stage.ask("vr", "status")
        rows.append([vr.get("state"), vr.get("first_person"), vr.get("flat_or_fading") or 0])
        stage.pause(.1)


def trial(stage):
    """A heavy gun laid down with X and picked up with A on a save copy: the hand has it again and the picture never leaves his eyes."""
    wheel, rows, tries = wheel_of(stage), [], []
    try:
        drawn(stage, wheel, HEAVY) or stage.unknown("the game does not offer the heavy gun")
        stage.sim("btn x press 150")
        stage.until("the gun out of the hand", lambda: not (stage.ask("arms").get("held") or {}).get("right"), 12)
        stage.pause(1.5)
        before = last_clip(stage)
        for yaw in (0, 35, -35, 0):  # it lies before his feet, or slid a little
            stage.head(yaw, -45)
            stage.pause(1)
            stage.picture(f"down-{len(tries)}")
            tries.append(dict(yaw=yaw, offers=stage.ask("arms", "inputs").get("offers")))
            stage.sim("btn a press 150")
            watch(stage, rows, 4)
            if (clip := last_clip(stage)).get("tick_ms") != before.get("tick_ms"):
                break
        stage.look("picked-up")
        stage.note(tries=tries, before=before, clip=clip, held=(held := stage.ask("gun", "slot")), pictures=rows)
        clip.get("clip") in CLIPS or stage.unknown(f"the game asked for no scene of a heavy gun: {clip}")
        stage.expect(clip["omitted"] and not clip["kept"], f"the scene stays out: {clip}")
        stage.expect(all(row == ["eyes", True, rows[0][2]] for row in rows), f"the picture stays in his eyes: {rows}")
        stage.expect(held.get("model") == HEAVY, f"the gun is in the hand again: {held}")
    finally:
        put_back(stage)
