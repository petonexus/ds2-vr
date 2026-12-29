"""Punches as a person throws them, and the things a person does with closed hands that are no punch."""
from human_motion import REST, Person
from melee_evidence import evidence

GUARD = {"l": (-.16, 1.36, -.24, 12, 35, 0), "r": (.16, 1.36, -.24, -12, 35, 0)}
AHEAD = 0, -.8, .8, -.8  # which way the player walks during each punch, so that three of them stay on the same ground
# The simulator takes a pose each 22 ms and the game draws a frame each 7, so the hand rests and then moves all at once. Over 9 cm
# in such a frame is lost tracking to the mod (core/punch_motion.cpp). No headset does that: none of the 147,996 poses of the session
# S026 repeats the one before. A blow that got no strike that way is given again.
SKIPPED_CM, TRIES = 9, 4


class Bout:
    MOVE, OPEN = "combo", dict(fist_l=(0, 0), fist_r=(0, 0))  # the strike of the bare hands, which rest open

    def __init__(self, stage, seed=21):
        self.stage, self.person, self.rows = stage, Person(stage, seed), []
        stage.note(melee=self.rows)

    def count(self, label, want, action, idle=1.3):
        """How many strikes the game chose during an action and the moment after it."""
        for _ in range(TRIES):
            before = evidence(self.stage)
            action()
            gap, step = round(1000 * self.person.gap), round(100 * self.person.step, 1)
            self.person.act(idle, l=REST["l"], r=REST["r"], walk=(0, 0), **self.OPEN)
            after = evidence(self.stage)
            strikes = after["count"] - before["count"]
            self.rows.append(dict(what=label, want=want, strikes=strikes, gap_ms=gap, step_cm=step,
                                  move=after["move"] if strikes > 0 else ""))
            if strikes < want:  # hands that the game keeps busy, or a piece beside them, let no fist strike
                arms = self.stage.ask("arms")
                self.rows[-1]["hands"] = dict(arms.get("held") or {}, near=[bool((arms.get("cargo") or {}).get(side, {}).get("near")) for side in ("left", "right")])
            if strikes >= want or step <= SKIPPED_CM:
                return
            self.rows[-1]["skipped"] = True

    def punch(self, side, walk=(0, 0), aim=None):
        """Both fists come up closed, index finger and all; one goes out from the shoulder at once and comes back. `aim` is how far to
        its own side and how high it goes, instead of the chest ahead. No scene has anybody to hit, and over 4 m/s the simulator loses
        the hand, so blows straight down at a hip and hooks from the belt are only in the offline grid (punch_grid_tests.cpp)."""
        person, sign = self.person, 1 if side == "r" else -1
        draw = person.rng.uniform
        if walk != (0, 0):
            person.act(.5, walk=walk)
        fist = (1, draw(.6, 1))
        person.act(draw(.28, .40), l=GUARD["l"], r=GUARD["r"], fist_l=fist, fist_r=fist)
        x, y, z, *turn = GUARD[side]
        person.act(.12, **{side: (x + .02 * sign, y - .03, z + .05, *turn)})
        head = person.pose["head"]
        aside, high = aim or (.05, draw(1.40, 1.50))
        out = person.miss((aside * sign, high, draw(-.68, -.60), *turn))
        person.act(draw(.17, .23), head=(sign * -.02, head[1] - .02, head[2] - .06, sign * 6, *head[4:]), **{side: out})
        kept = person.gap, person.step
        person.act(.24, head=head, l=GUARD["l"], r=GUARD["r"])
        person.gap, person.step = kept

    def straps(self):
        fist = (1, .9)
        self.person.act(.45, l=(-.20, 1.30, -.15, 0, 20, 0), r=(.20, 1.30, -.15, 0, 20, 0))
        self.person.act(.7, fist_l=fist, fist_r=fist)
        self.person.act(.3, l=(-.20, 1.20, -.20, 0, 20, 0), r=(.20, 1.20, -.20, 0, 20, 0))

    def reach_down(self):
        self.person.act(.35, r=(.18, .80, -.62, 0, -10, 0), fist_r=(.9, .5), late=.25)
        self.person.act(.3, r=(.2, .95, -.40, 0, 10, 0))

    def reach_back(self):
        self.person.act(.4, r=(.24, 1.56, .16, 0, 70, 0))
        self.person.act(.3, fist_r=(.9, .4))
        self.person.act(.2, fist_r=(0, 0))

    def fix_headset(self):
        self.person.act(.4, l=(-.11, 1.70, -.06, 0, 60, 0), r=(.11, 1.70, -.06, 0, 60, 0), fist_l=(.8, .3), fist_r=(.8, .3), late=.2)
        self.person.act(.5, l=(-.11, 1.73, -.09, 0, 60, 0), r=(.11, 1.67, -.04, 0, 60, 0))

    def look(self):
        """With both hands up: on bare snow before far mountains nothing else shows whether the eyes differ (S116/018)."""
        self.person.act(.6, l=(-.15, 1.52, -.42, 0, 60, 0), r=(.15, 1.52, -.42, 0, 60, 0), fist_l=(0, 0), fist_r=(0, 0))
        self.stage.look("end")

    def verdict(self, wants):
        for row in self.rows:
            if row["want"] == wants and not row.get("skipped"):
                self.stage.expect(row["strikes"] == wants and (not wants or row["move"] == self.MOVE),
                                  f"{row['what']}: {wants} strike(s) of its own kind, and the game chose {row['strikes']} {row['move']}"
                                  f" ({'; '.join(f'{r['what']} {r['strikes']}/{r['want']}' for r in self.rows)})")
        seen = {row["what"] for row in self.rows if not row.get("skipped")}
        for row in self.rows:
            if row["want"] == wants and row["what"] not in seen:
                self.stage.unknown(f"{row['what']}: {TRIES} times the simulator moved the hand by over {SKIPPED_CM} cm at once")


class Crate(Bout):
    """A piece of cargo in the right hand: swung without a stop, carried on a walk, and dropped by opening the hand. Held by the grip
    alone, as in all 1,588 frames with cargo of the headset session S026: a pulled trigger takes the blow away."""
    HELD = (1, 0)
    MOVE, OPEN = "cargo", dict(fist_l=(.3, 0), fist_r=HELD)

    def right(self):
        arms = self.stage.ask("arms")
        return (arms.get("cargo") or {}).get("right") or {}, bool((arms.get("held") or {}).get("cargo_right"))

    def take(self):
        self.stage.ask("arms", "drop")
        self.person.act(2, fist_r=self.HELD, fist_l=(.3, 0))
        self.piece = self.right()[0].get("held_id")
        if not self.piece:
            self.stage.broken("need a piece from the back in the right hand")
        # With nobody known to be in the game's reach the mod keeps every swing for a throw: the game's own blow flings the crate away.
        self.blows = int(self.stage.ask("fists").get("reach") is True)
        self.stage.note(blows=self.blows)

    def count(self, label, want, action, idle=1.3):
        """The strikes, and whether the piece is still in the hand or by which way it left."""
        before = self.right()[0]
        super().count(label, want, action, idle)
        after, held = self.right()
        self.rows[-1].update(held=held and after.get("held_id") == self.piece,
                             left={way: after[way] - before[way] for way in ("put_down", "thrown", "stowed") if after[way] != before[way]})

    def where(self):
        """The back, a hand, or neither: then it lies in the world, near the hand or not."""
        lists = self.stage.ask("arms", "cargo")
        for place in ("right", "left", "back"):
            if self.piece in (lists.get(place) or []):
                return place
        return "unknown" if not lists.get("ok") else "beside the hand" if self.right()[0].get("nearest_id") == self.piece else "in the world"

    def carry(self, label, action):
        """The crate on a walk: when the game ran and when the hand was empty, in seconds of the walk, and where the crate is after it."""
        seen = []

        def look(t):
            if not seen or t - seen[-1][0] >= .08:
                seen.append((round(t, 2), bool(self.stage.ask("vr", "status").get("running")), self.right()[1]))
        self.count(label, 0, lambda: action(look))
        self.rows[-1].update(ran=next((t for t, runs, _ in seen if runs), None), empty=next((t for t, _, held in seen if not held), None),
                             where=self.where())

    def swing(self, other=.3, walk=(0, 0)):
        """Drawn back at the hip, through the enemy and on across the body: the hand never stops where it hit."""
        person, draw = self.person, self.person.rng.uniform
        person.act(.35, r=(.27, 1.18, -.12, -15, 30, 0), fist_l=(other, 0), walk=walk)
        head = person.pose["head"]
        person.act(draw(.22, .30), r=person.miss((.06, draw(1.30, 1.42), -.62, 15, 25, 0)), head=(-.02, head[1] - .02, -.06, 8, -6, 0))
        kept = person.gap, person.step
        person.act(.22, r=(-.12, 1.20, -.44, 40, 15, 0))
        person.act(.35, r=(.20, 1.05, -.24, 0, 25, 0), head=head)
        person.gap, person.step = kept

    def drop(self):
        """Opens the hand in front of the player and times the piece leaving it."""
        stage, person, seen = self.stage, self.person, {}
        for row in self.rows:
            # The game's own blow with a crate costs it.
            stage.expect(row.get("held", True) or (row["strikes"] and not row["left"]), f"the piece stays in the closed hand: {row['what']}, and it left by {row['left']}")
        before, _ = self.right()
        person.act(.5, r=(.18, 1.10, -.40, 0, 20, 0))
        opened = stage.clock() + .05  # half of the closing time below: the fingers are half open

        def look(_):
            after, still = self.right()
            if "ms" not in seen and not still:
                seen.update(ms=round(1000 * (stage.clock() - opened)), thrown=after["thrown"] - before["thrown"])

        person.act(2, fist_r=(0, 0), close=.10, watch=look)
        stage.note(drop=seen)
        self.dropped = seen

    def verdict_drop(self, limit=300):
        self.stage.expect(self.dropped, "opening the hand drops the piece within two seconds")
        self.stage.expect(not self.dropped["thrown"], "a hand that opens at rest throws nothing")
        self.stage.expect(self.dropped["ms"] <= limit, f"the piece leaves as the hand opens, not {self.dropped['ms']} ms later")
