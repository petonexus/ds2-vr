from given_gun import drawn, given_back, put_back, wheel_of

GUNS = (65, 64, 71, 75, 69, 140, 55, 59, 57)  # of each make that no scene has, those not fired yet
AHEAD, ASIDE, AWAY, UNDER = (.08, 1.34, -.10, 0, 90, 0), (.08, 1.34, -.10, 20, 115, 0), (-.25, 1.10, -.10, 0, 60, 0), (.06, 1.32, -.38, 50, 0, -90)
LOW, FAR = (.12, 1.15, .02, 0, 90, 0), (.12, 1.31, -.60, 0, 0, 0)  # the heavy one: its handle is on top, 64 cm ahead and 17 cm up


def one(stage, wheel, model):
    if not drawn(stage, wheel, model):
        return dict(model=model, offered=False)
    row = dict(model=model, offered=True)
    stage.head(0, -20)
    ahead, handle = (LOW, FAR) if model == 140 else (AHEAD, UNDER)
    for name, left, grip in (("open", AWAY, 0), ("held", handle, 1)):
        stage.hands(left=left, right=ahead)
        stage.pause(.5)
        stage.sim(f"grip l {grip}"), stage.pause(1)
        row[name] = {key: (stage.ask("arms").get("retarget") or {}).get(key) for key in ("supporting", "support_hold")}
        stage.look(f"gun-{model}-{name}")
    row["rounds"] = stage.ask("vr", "status").get("wrist_ammo")
    stage.sim("grip l 0", "head pose 0 1.7 0 0 0 0")
    stage.hands(left=AWAY, right=ASIDE)
    before = stage.ask("gun").get("shots") or 0
    for side, wait in (("l", 1.2), ("r", .4)):
        stage.sim(f"trigger {side} 1"), stage.pause(wait)
    stage.look(f"gun-{model}-shot")
    stage.sim("trigger r 0", "trigger l 0")
    stage.until("him on foot again", lambda: (stage.ask("arms").get("held") or {}).get("action") == 1, 20)
    return row | {"fired": (stage.ask("gun").get("shots") or 0) - before}


def trial(stage):
    """Each launcher and odd gun in turn, made by the game on a save copy: held with both hands, then shot high over the valley."""
    wheel, rows = wheel_of(stage), []  # one that comes down near him knocks him over: a trial that fails has its scene loaded again
    try:
        for model in GUNS:
            stage.note(guns=rows.append(one(stage, wheel, model)) or rows)
        stage.expect(all(row["offered"] for row in rows), "the game makes them")
        stage.expect(all(row["held"]["supporting"] and not row["open"]["supporting"] for row in rows), "the closed left hand holds each")
        stage.expect(all(row["fired"] for row in rows if 60 <= row["model"] < 76), "one pull fires each launcher")
        stage.expect(all(row["rounds"]["shown"] and row["rounds"]["loaded"] for row in rows if 60 <= row["model"] < 76), "the wrist shows the rounds of each launcher")
    finally:
        put_back(stage)
    given_back(stage)
