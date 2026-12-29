"""The arm of a player who throws a hand grenade by opening the fist, taken from his own swing."""
import math

# Session S026, 820.87 s: ms, then the right grip in millimetres, with the eyes at 1.7 m. The fist opens at 400.
SWING = ((22, 408, 1658, -2), (55, 418, 1654, 55), (96, 417, 1640, 106), (128, 411, 1625, 133), (162, 403, 1607, 149), (197, 390, 1599, 132),
         (231, 369, 1609, 79), (265, 334, 1648, -10), (299, 285, 1711, -138), (332, 199, 1788, -313), (366, 86, 1775, -497), (400, 26, 1661, -595),
         (434, -6, 1581, -588), (469, -21, 1563, -538), (503, -27, 1583, -508))
SLOW = 2.0  # a simulated hand moves in steps of 14 to 43 ms. At 1.35 two strokes in three read as a hand that is lowered.


def swing(t):
    ms = t * 1000 / SLOW
    i = next((n for n in range(1, len(SWING)) if SWING[n][0] >= ms), len(SWING) - 1)
    a, b = SWING[i - 1], SWING[i]
    u = max(0, min(1, (ms - a[0]) / (b[0] - a[0])))
    return (*((p + (q - p) * u) / 1000 for p, q in zip(a[1:], b[1:])), 0, 70, 0)


def throw(person):
    """The fist is closed already. It opens on the way, a little before his did because the bench is late with it, and closes again at once
    for the next one. The bench's longest wait between two poses of the stroke, in milliseconds."""
    person.act(.5 * SLOW, r=swing, fist_r=(0, 0), late=.32 * SLOW, close=.02)
    gap = round(person.gap * 1000)
    person.act(.25)
    person.act(.45, r=swing(0), fist_r=(1, .1))
    return gap


def throw_all(stage, wheel, person, stock, tries=16):
    """Stroke after stroke until no grenade is left, and what the game and the mod said of each."""
    def said():
        """The game takes the player's camera now and then, and has no answer meanwhile."""
        stage.until("the game's answer about the grenade", lambda: stage.ask("arms", "grenade").get("ok"), 8)
        return wheel.native()

    def wait(test, seconds):
        began = stage.clock()
        while not (done := test()) and stage.clock() - began < seconds:
            person.act(.1)
        return round(stage.clock() - began, 2) if done else None
    rows = []
    stage.note(last_grenade=rows)
    while stock() and len(rows) < tries:
        aims = wait(lambda: wheel.held().get("state") == 4, 6)
        before, left, edge = said(), stock(), stage.ask("arms", "ledge")
        gap = throw(person)
        wait(lambda: said()["created"] != before["created"], 2)
        after = said()
        last, hand = after.get("last") or {}, after.get("hand_place")
        apart = round(math.dist(last["start"], hand), 3) if hand and last.get("start") else None  # from where the mod says the hand is
        rows.append(dict(left=left, aims_s=aims, edge=[edge.get("offered"), edge.get("holding")], gap_ms=gap, flew=after["created"] - before["created"],
                         after_ms=last.get("tick", 0) - after["opened_tick"], early=after["early"], places=after.get("hand_places"), apart=apart, start=last.get("start"), velocity=last.get("velocity"), states=after["states"][-6:]))
        wait(lambda: not stock(), .5)
    return rows
