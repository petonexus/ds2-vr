import math

SIDES = ("left", "right")


def fingertips(stage):
    """Each fingertip from its wrist, in the pose that the mod wrote."""
    written = (now := stage.ask("arms")).get("written") or {}
    tips, joints = written.get("fingertips") or {}, written.get("joints") or {}
    if set(tips) != set(SIDES):
        stage.broken(f"not on foot: the game draws no fingers ({sorted(tips)})")
    if any((now.get("held") or {}).get(side) for side in SIDES):
        stage.unknown("a hand holds a strap, and then its fingers are the game's: use a scene with nothing on the back")
    stage.expect(all(tip["difference"] < 0.001 for hand in tips.values() for tip in hand.values()),
                 "the fingers are the same in both spaces of the pose")
    return {(side, finger): [a - b for a, b in zip(tip["model"], joints[f"{side}_wrist"]["model"])]
            for side in SIDES for finger, tip in tips[side].items()}


def trial(stage):
    """The grip closes three fingers, the trigger the index and a touch the thumb, on each hand, as far as they are pressed."""
    stage.hands(left=(-0.12, 1.5, -0.36, 0, 45, 0), right=(0.12, 1.5, -0.36, 0, 45, 0))  # upright it would be a thumb up
    rest = {}

    def look(name, *pressed, moved=None, side=None):
        """Presses only this, takes a picture and says how many centimetres each fingertip (of this hand, or both) is from its rest."""
        stage.sim("input clear", *pressed)
        stage.pause(0.4)
        stage.look(name, moved=moved)
        now = fingertips(stage)
        gone = {tip: round(100 * math.dist(now[tip], rest.setdefault(tip, now[tip])), 1) for tip in now if side in (None, tip[0])}
        stage.note(**{name: {f"{side} {finger}": cm for (side, finger), cm in gone.items()}})
        return gone

    look("open")
    for hand, side in zip("lr", SIDES):  # one hand at a time: both triggers or both grips hold the straps, and the fingers are then the game's
        half = look(f"{hand}_half", *(f"{what} {hand} 0.5" for what in ("grip", "trigger")), moved="open", side=side)
        closed = look(f"{hand}_closed", *(f"{what} {hand} {on}" for what, on in (("grip", 1), ("trigger", 1), ("thumbrest", "on"))), moved=f"{hand}_half", side=side)
        for tip, cm in closed.items():
            stage.expect(cm > 2.5 and (tip[1] == "thumb" or cm - 1.5 > half[tip] > 1.5), f"{' '.join(tip)}: {half[tip]} cm half closed, {cm} cm closed")
    for name, pressed, wanted in (("grip", "grip l 1", {("left", finger) for finger in ("middle", "ring", "little")}), ("trigger", "trigger r 1", {("right", "index")}),
                                  ("touch", "thumbrest l on", {("left", "thumb")}), ("stick", "stick r 0.4 0", {("right", "thumb")}), ("open_again", "input clear", set())):
        bent = {tip for tip, cm in look(name, pressed).items() if cm > 0.5}
        stage.expect(bent == wanted, f"{pressed} bends {sorted(wanted)}, and bent {sorted(bent)}")
