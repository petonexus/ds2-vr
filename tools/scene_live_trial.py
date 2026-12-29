"""A scene that the game itself plays, on the way out of the player's room, seen each way that the VR panel offers (issue 147). It comes
after the loading screen that follows the second choice with Y, and lasted longer than 90 s in run S127."""
import numpy
from PIL import Image

from room_trial import ACTS, change_place, neutral, pages
from scene_pair_trial import ENOUGH, RELIEF, depth_of, for_each_eye, plain
from stage import Failed, Unknown

WINDOW, AROUND = 1, 2  # scene_way of the VR panel
FILM = 19  # the raised state of a film that the game plays from a file: flat, and no scene to look at in depth
PAUSED = 30  # the raised state of a menu that stops the game, up for a moment at the end of the loading screen too
WATCH = 5  # seconds that a pause is watched for: a press that was repeated ended it 0.9 or 1.8 s later
SAID = "VR: his body in the scene: "
PRESSED = "VR: the menu button in a scene, "
ONLY_MENU = "scene.only_menu"  # 0 lets the back button pause a scene again


def raised(stage):
    now = stage.ask("scene")
    if "states" not in now:
        stage.unknown("this build has no `scene` command")
    return set(now["states"])


def playing(stage):
    states = raised(stage)
    return bool(ACTS - {FILM} & states) and PAUSED not in states and not pages(stage)


def over(stage):
    """The scene is gone, and not only behind a pause."""
    states = raised(stage)
    return not ACTS - {FILM} & states and PAUSED not in states and not pages(stage)


def told(stage, said=SAID):
    """What the mod wrote of the player's body, or of something else, since run() began. An older scene of the same opening does not answer for this one."""
    log = stage.sim_folder / "profile" / "AppData" / "Local" / "ds2vr" / "ds2vr.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.exists() else []
    return [line.split(said, 1)[1] for line in lines if said in line][stage.context.get("told_before", {}).get(said, 0):]


def way(stage):
    return (stage.ask("panel").get("fit") or {}).get("scene_way")


def choose(stage, wanted):
    stage.ask("panel", "set", "scene_way", str(wanted))
    if way(stage) != wanted:
        stage.broken(f"the panel did not take scene_way {wanted}, it has {way(stage)}: a picture from now on would answer for another way")


def choices(stage):
    """The times that a scene brought the game's own picture for an answer that the mod's strip of prompts does not hold."""
    log = stage.sim_folder / "profile" / "AppData" / "Local" / "ds2vr" / "ds2vr.log"
    return [line for line in (log.read_text(encoding="utf-8", errors="replace").splitlines() if log.exists() else []) if "for an answer to choose" in line]


def drawn(stage, shown):
    """Both eyes from the scene, in the window or around him."""
    now = stage.ask("scene")
    return now.get("pair") == "drawing" and now.get("shown") == shown and stage.ask("vr", "status")["state"] == ("screen" if shown == "window" else "eyes")


def has_picture(stage, name):
    return not any(plain(stage.folder / f"{name}_{eye}.png") for eye in ("left", "right"))


def in_the_window(stage, answers):
    """As a player without a choice of their own sees it."""
    chosen = way(stage)
    answers.append((chosen == WINDOW, f"the window is the way of a player who chose none: scene_way {chosen}"))
    if chosen != WINDOW:
        choose(stage, WINDOW)

    def on_the_glass():
        record = drawn(stage, "window") and stage.picture("window", full=True)
        return record if record and for_each_eye(record) and has_picture(stage, "window") else None

    record = stage.until("a picture for each eye in the window", on_the_glass, 15)
    count, spread, _ = depth_of(stage, "window", record)
    stage.note(scene_relief_px=[count, spread])
    answers.append((None if count < ENOUGH else spread >= RELIEF, f"the window has depth: {spread} px between near and far at {count} places"))


def whose_body(stage, answers):
    """A scene can move the player's own body or bring one of its own."""
    try:
        stage.until("a line of the mod on the player's body", lambda: told(stage), 4)
    except Failed:
        pass
    lines = told(stage)
    moved = any(line.startswith("moved by it") for line in lines)
    answers.append((moved or (None if not lines or all(line.startswith("unknown") for line in lines) else False),
                    f"the scene moves the player's own body: {lines[-1:] or 'the mod wrote nothing'}"))


def sign(stage):
    """All that could tell of a pause."""
    menu, now = stage.ask("menu"), stage.ask("scene")
    return {"pages": menu.get("pages") or [], "mode": menu.get("mode"), "states": now.get("states") or [], "pair": now.get("pair")}


def apart(stage, one, other):
    """How far two pictures of the left eye differ, in steps of grey: a film goes on, and a pause does not."""
    one, other = (numpy.asarray(Image.open(stage.folder / f"{name}_left.png").convert("L"), dtype=numpy.float32) for name in (one, other))
    return round(float(numpy.abs(one - other).mean()), 3)


def pause(stage, answers):
    """One short press of the menu button is one pause, which stays until the next press."""
    before, rows = sign(stage), []
    stopped = lambda row: bool(row["pages"]) or row["mode"] != before["mode"] or (PAUSED in row["states"] and PAUSED not in before["states"])
    stage.picture("pause_before")
    stage.press("menu")
    began, first, pictures = stage.clock(), None, {1.5: "pause_early", WATCH: "pause_late"}
    while stage.clock() - began < WATCH + .2 or first is not None and rows[-1]["s"] - rows[first]["s"] < WATCH:
        stage.pause(.2)
        rows.append({"s": round(stage.clock() - began, 2), **sign(stage)})
        first = len(rows) - 1 if first is None and stopped(rows[-1]) else first
        for at in [at for at in pictures if stage.clock() - began >= at]:
            stage.picture(pictures.pop(at))
    changes = {"by_the_press": apart(stage, "pause_before", "pause_early"), "while_paused": apart(stage, "pause_early", "pause_late")}
    stage.note(scene_pause=rows, scene_pause_changes=changes)
    if first is None:
        answers.append((None, f"the pause shows in no page and no state: read the pictures pause_before, pause_early and pause_late, {changes}"))
    else:
        answers.append((all(map(stopped, rows[first:])), f"the pause shows {rows[first]['s']} s after the press and stays the "
                                                         f"{round(rows[-1]['s'] - rows[first]['s'], 1)} s that it was watched"))
    if stopped(rows[-1]) or first is None and changes["while_paused"] < .05:  # one that closed by itself would be opened again
        stage.press("menu")
    try:
        stage.until("the scene in the window again", lambda: playing(stage) and not stopped(sign(stage)) and drawn(stage, "window"), 8)
        answers.append((True, "the next press ends the pause, and the window comes back"))
    except Failed as why:
        stage.picture("pause_after")
        answers.append((False, str(why)))


def back(stage, answers):
    """The back button is left to what a scene asks. Without the mod's word it pauses this one, or the first half would prove nothing."""
    if not any(ok and text.startswith("the pause shows") for ok, text in answers) or not playing(stage):
        return

    def pauses(seconds):
        stage.press("b")
        began = stage.clock()
        while stage.clock() - began < seconds:
            stage.pause(.2)
            if PAUSED in raised(stage):
                return True
        return False

    alone = not pauses(3)
    if not alone:
        stage.press("menu")
        stage.until("the scene after the pause", lambda: playing(stage), 8)
    stage.ask("set", ONLY_MENU, "0")
    try:
        before = pauses(3)
        if before:
            stage.press("menu")
            stage.until("the scene after the pause", lambda: playing(stage), 8)
    finally:
        stage.ask("set", ONLY_MENU, "1")
    answers.append((alone and (before or None), f"the back button pauses no scene, and does with {ONLY_MENU} 0: {not alone}, {before}"))


def around(stage, answers, height):
    """The scene without a screen."""
    choose(stage, AROUND)
    stage.until(f"the scene for scene_way {AROUND}", lambda: drawn(stage, "around"), 10)
    for look, (yaw, pitch) in {"ahead": (0, 0), "left": (60, 0), "right": (-60, 0), "down": (0, -50)}.items():
        stage.head(yaw=yaw, pitch=pitch, y=height)
        stage.pause(.6)
        stage.picture(f"around_{look}")
    stage.head(y=height)
    answers.append((drawn(stage, "around") and has_picture(stage, "around_ahead"), f"a picture around him for scene_way {AROUND}: {told(stage)[-1:]}"))


def run(stage):
    if stage.context.get("scene") != "private-room":
        stage.unknown("use the named save copy `private-room`")
    raised(stage)  # an old build is told now, and not after three minutes
    stage.context["told_before"] = {said: len(told(stage, said)) for said in (SAID, PRESSED)}
    answers, beyond, faulted = [], None, stage.ask("status")["faults"]
    height = neutral(stage)  # measured in the room: a scene has no first person to measure by

    def scene(stage, _):
        """In the place of the two pictures and the pause that the way out takes by itself."""
        try:
            stage.until("the scene without a menu over it", lambda: playing(stage), 5)
        except Failed:
            return
        faults = stage.ask("status")["faults"]
        try:
            for part in (in_the_window, whose_body, pause, back, lambda *both: around(*both, height)):
                before = len(answers)
                try:
                    part(stage, answers)
                except Failed as why:
                    answers.append((False, str(why)))
                if over(stage):  # what it no longer showed is nobody's fault
                    answers[before:] = [(ok or None, f"{text} (the scene ended meanwhile)") for ok, text in answers[before:]]
                    break
        finally:
            stage.ask("panel", "set", "scene_way", str(WINDOW))
            stage.head(y=height)
            answers.append((way(stage) == WINDOW, f"the window is the way again: scene_way {way(stage)}"))
            answers.append((stage.ask("status")["faults"] == faults, "the mod did not fault in the scene"))
            stage.note(scene_answers=[{"ok": ok, "text": text} for ok, text in answers], scene_body=told(stage),
                       scene_presses=told(stage, PRESSED))

    try:
        change_place(stage, most=12, leave=True, scene=scene)
    except (Failed, Unknown) as why:  # the way out is a trial of its own: what the scene said comes first
        beyond = why
    stage.note(scene_choices=choices(stage))
    if beyond:  # said before the first red answer ends this
        stage.note(way_out=f"not reached: {beyond}")
    if not answers:
        stage.unknown(f"no scene came on the way out: {beyond or 'the way out had none'}")
    for ok, text in answers:
        if ok is not None:
            stage.expect(ok, text)
    if unclear := [text for ok, text in answers if ok is None]:
        stage.unknown("; ".join(unclear))
    if beyond:  # a long scene that A did not end in time took nothing from what was seen of it (S061)
        stage.expect(stage.ask("status")["faults"] == faulted, "the mod did not fault on the way out")
