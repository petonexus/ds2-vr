from human_melee import Bout
from melee_evidence import own_blows
from quick_punch import SERIES, action, row

THIRDS, TRIES = (SERIES["three"], (0, .7, 1.4)), 3


@own_blows
def trial(stage):
    """With punch.combo the third of left, right and one more is the game's kick, and each punch still has one blow. Scene slope-2.
    Nobody is there to be hit, so it is asked for at 2. How near a kick brings him to an enemy only a fight can say. All series are
    thrown before the first is judged: whether the kick comes may hang on the pace. The mod's log has how long each took (`row_ms`)."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if action(stage) != 1 or stage.ask("gun").get("gun"):
        stage.broken("start on foot with empty hands")
    counts = lambda: {name: stage.ask("fists", "status").get(name, 0) for name in ("steps_asked", "steps_came", "kicks_asked", "kicks_came")}
    bout, rows, whole, missing = Bout(stage), [], [], []
    try:
        bout.person.act(1)
        for combo in (2, 0):
            stage.ask("set", "punch.combo", str(combo))
            for starts, first in ((starts, first) for starts in THIRDS for first in "rl"):
                for _ in range(TRIES):
                    stage.pause(1.5)  # so that the punches of the try before do not count
                    before = counts()
                    good = row(bout, rows, f"punch.combo {combo}, {starts[1]} s apart", starts, first)
                    rows[-1].update({name: now - before[name] for name, now in counts().items()})
                    if good:
                        whole.append((combo, rows[-1]))
                        break
                else:
                    missing.append(f"{rows[-1]['what']} from {first}")
        for told in rows:
            stage.expect(told["blows"] == told["thrown"], f"one blow for each punch ({told})")
        for combo, told in whole:
            if combo:
                stage.expect(told["kicks_came"] == 1, f"with punch.combo 2 the third punch is a kick ({told})")
            else:
                stage.expect(not told["kicks_asked"] and not told["steps_asked"], f"with punch.combo 0 every punch is a fist ({told})")
        if missing:
            stage.unknown(f"the simulator did not give three punches: {missing}")
    finally:
        stage.ask("set", "punch.combo", "0")  # as every opening starts
        stage.sim("input clear"), stage.hands()
