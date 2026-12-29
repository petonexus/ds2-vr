"""What lab/trials/cardcheck.py and cardnone.py do and write down: the launcher's check of the card (launcher/check.py) against a running game, and
what a pair costs without made pictures. The files of the check go to the trial's own folder, never to the lab."""
import json
import math
import shutil

import gpu_meter
from card_time import CardTime, spent
from launcher import check, fit

BRIEF = 5  # seconds of calm in place of the launcher's 30, where only what comes after them is tried
MIDDLE = 8  # seconds at the second scale before something comes between
MOST_MB = 400  # more card memory than before: DLSS keeps each size it was asked for, and the rule takes no more than this for a larger scale
SETTLES, VISIT = 3, 10  # seconds, without made pictures


class Watch:
    """Asks the game on behalf of the check, looks around slowly while that waits, and keeps the pairs, the card's work and its memory."""

    def __init__(self, stage, tried=None, event=None):
        self.stage, self.meter, self.game = stage, CardTime(), stage.state().get("pid")
        self.first, self.rows, self.going = self.meter.read(), [], True
        self.tried, self.event, self.there = tried, event, 0  # what happens MIDDLE seconds into this scale

    def ask(self, *words):
        reply = self.stage.ask(*words)
        if words == ("vr", "status"):
            card = sum(ms for (pid, _, engine), ms in spent(self.first, self.meter.read()).items() if pid == self.game and engine == "3D")
            board = gpu_meter.meter.read() or {}
            self.rows.append({"at": round(self.stage.clock(), 2), "scale": check.share(reply), "state": reply.get("state"), "pairs": reply.get("pairs", 0),
                              "card_ms": card, "failures": reply.get("xr_failures", 0), "used_mb": (reply.get("game_memory") or {}).get("used_mb"),
                              **{key: board.get(key) for key in ("busy_percent", "mhz", "watts")}})
        return reply

    def sleep(self, seconds):
        end = self.stage.clock() + seconds
        while (now := self.stage.clock()) < end:
            self.stage.sim_sample(f"head pose 0 1.7 0 {25 * math.sin(math.tau * now / 8):.2f} 0 0")
            self.stage.pause(.05)
        if self.event and self.rows and self.rows[-1]["scale"] == self.tried:
            self.there += seconds
            if self.there >= MIDDLE:
                event, self.event = self.event, None
                event(self)

    def between(self, began, ended):
        """The pairs a second and the card's time for one from here to there."""
        rows = [row for row in self.rows if began <= row["at"] <= ended]
        pairs = max(1, rows[-1]["pairs"] - rows[0]["pairs"])
        mean = lambda key: round(sum(known) / len(known)) if (known := [row[key] for row in rows if row[key]]) else None
        return {"scale": rows[0]["scale"], "per_s": round(pairs / (rows[-1]["at"] - rows[0]["at"]), 1), "card_ms": round((rows[-1]["card_ms"] - rows[0]["card_ms"]) / pairs, 2),
                "used_mb": rows[-1]["used_mb"], "failures": rows[-1]["failures"] - rows[0]["failures"],
                **{key: mean(key) for key in ("busy_percent", "mhz", "watts")}}


def run(stage):
    """The whole check, then two short ones that something cuts: the panel, and the end of the game as the launcher sees it."""
    status = lambda: stage.ask("vr", "status")
    before, folder = status(), stage.folder.parents[1]
    first = check.share(before)
    if first is None or before.get("one_eye") or not before.get("own_frames"):
        stage.unknown("this opening does not make its frames from both eyes")
    second, memory = check.other(first), lambda: (status().get("game_memory") or {}).get("used_mb") or 0

    def checked(name, calm, event=None):
        lab, watch, usual = stage.folder / name, Watch(stage, second, event), check.CALM
        lab.mkdir()
        try:
            check.CALM = calm
            words = check.Check(lab, folder.name, watch.ask, lambda: watch.going, sleep=watch.sleep, clock=stage.clock).go()
        finally:
            check.CALM = usual
        (lab / "rows.json").write_text(json.dumps(watch.rows), encoding="utf-8")
        stage.note(**{name: words})
        return lab, watch, words

    try:
        lab, watch, words = checked("whole", check.CALM)
        # The launcher's message is for the player. Verify the result and both interruptions independently of that copy.
        result = lab / check.RESULT
        stage.expect(result.is_file(), f"the check goes to its end: {words}")
        saved = json.loads(result.read_text(encoding="utf-8"))
        visits = saved["visits"]
        stage.expect(saved["run"] == folder.name and len(visits) == 4, "all four measurements belong to this run")
        rows = [watch.between(began, ended) | {"drawn": drawn} for _, began, ended, drawn in visits]
        used = rows[0]["used_mb"] or 0  # at the end of the first visit: until then the place itself still fills the card
        stage.note(rows=rows, seconds=round(watch.rows[-1]["at"] - watch.rows[0]["at"]), used_mb=[used, memory()])
        stage.expect([row["scale"] for row in rows] == [first, second, second, first], f"the scale goes {first}, {second}, {second}, {first}")
        stage.expect(check.share(status()) == first and not (lab / check.MARKER).exists(), "and is as it was afterwards")
        sizes = [drawn and drawn[0] * drawn[1] / scale ** 2 for scale, _, _, drawn in visits]
        stage.expect(all(sizes) and max(sizes) < 1.03 * min(sizes), f"the game draws the size that each scale asks for: {[row['drawn'] for row in rows]}")
        stage.expect(not any(row["failures"] for row in rows), "no frame of the headset failed")
        stage.expect(memory() - used < MOST_MB, f"the card's memory grew by less than {MOST_MB} MB")

        lab, watch, words = checked("panel", BRIEF, lambda watch: stage.press("menu"))
        stage.expect(watch.event is None and status().get("panel") is True and not (lab / check.RESULT).exists(),
                     f"the panel ends the check: {words}")
        stage.expect(check.share(status()) == first and not (lab / check.MARKER).exists(), "and the scale is as it was, behind the panel")
        stage.press("b")
        stage.until("the panel is shut", lambda: status().get("panel") is False, 5)

        lab, watch, words = checked("closed", BRIEF, lambda watch: setattr(watch, "going", False))
        stage.expect(not watch.going and (lab / check.MARKER).is_file() and not (lab / check.RESULT).exists(),
                     f"closing the game leaves the scale to restore: {words}")
        home, key = lab / "fit.json", "own_" + check.KEY
        shutil.copyfile(folder / "profile/AppData/Local/ds2vr/fit.json", home)  # as the runner brings it home after a headset session
        kept = lambda: fit.values(json.loads(home.read_text(encoding="utf-8"))).get(key)
        stage.expect(kept() == second, f"a game that is gone in the middle leaves {second} in its settings")
        check.put_back(lab)
        stage.expect(kept() == first and not (lab / check.MARKER).exists(), f"and the launcher puts {first} back there")
    finally:
        stage.ask("panel", "close"), stage.ask("panel", "set", check.KEY, str(first)), stage.neutral()


def none(stage):
    """What a pair costs when the game draws every picture, there and back: in Maximum at 70 %, which draws as many pixels as Detail at 80 %, and at 100 %;
    in Detail at 80 and 100 %. To be read beside the rows of `cardcheck` in the same place."""
    status = stage.ask("vr", "status")
    if status.get("own_frames") or status.get("frame_generation") or check.share(status) is None:
        stage.unknown("this opening makes pictures: leave DS2VR_OWN_FRAMES out, and OFXR off")
    least, watch, rows = 70 if status.get("eye_height", 0) > 2016 else 80, Watch(stage), []
    try:
        for scale in (least, 100, 100, least):
            stage.ask("panel", "set", check.KEY, str(scale)), watch.sleep(SETTLES)
            watch.ask("vr", "status")
            began = watch.rows[-1]["at"]
            for _ in range(VISIT // 2):
                watch.sleep(2), watch.ask("vr", "status")
            rows.append(watch.between(began, watch.rows[-1]["at"]) | {"drawn": check.Check(None, "", stage.ask, None).drawn()})
            stage.note(rows=rows, eye_height=status.get("eye_height"))
    finally:
        stage.ask("panel", "set", check.KEY, str(check.share(status))), stage.neutral()
    stage.expect([row["scale"] for row in rows] == [least, 100, 100, least], "each scale was drawn")
    stage.expect(all(row["state"] == "eyes" for row in watch.rows) and not any(row["failures"] for row in rows), "the view stayed up")
