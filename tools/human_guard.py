"""Both fists closed together before the face, as a person holds them, and the arms of somebody who does something else."""
from human_motion import REST, Person, watch
from native_control_evidence import dodge_requests, guard_result, held_flags, is_dodge, jump_again, jump_sample, poll, quiet, wait_on_foot

# The player between two blows (run S026, 1672 s): 15 to 17 cm below the eyes, 12 to 15 cm ahead, forearms 0.62 to 0.65
# upright with the thumbs toward the face. An angle past 90 degrees is a hand whose fingers point up.
RAISED = {"l": (-.07, 1.55, -.12, 0, 128, 0), "r": (.08, 1.53, -.15, 0, 131, 0)}
EVERY = .15  # seconds between two looks at the pad
PULLED = 200  # of 255. Fists closed as he closes them press less than this by themselves, so only the guard gets there.


class Arms:
    def __init__(self, stage, seed=5):
        self.stage, self.person, self.rows = stage, Person(stage, seed), []
        stage.note(arms=self.rows)

    def watched(self, label, action, want, most=30):
        """Runs an action of the person and reads the game's own guard flags all the while, not only at its end. Without a guard no
        trigger may pass `most`: 30 leaves room for an index finger that rests on it, 0 is for hands that have left it."""
        person, seen, pulls, last = self.person, [], [], [-EVERY]
        plain = person.act

        def look(t):
            if t - last[0] >= EVERY or t < last[0]:
                last[0] = t
                pad = poll(self.stage, xr=True)
                pulls.append(max(pad["lt"], pad["rt"]))
                least = PULLED if want else most
                seen.append((pad["lt"] > least, pad["rt"] > least, *guard_result(held_flags(self.stage, self.stage.ask("arms")))))

        person.act = lambda seconds, **to: plain(seconds, **{"watch": look, **to})
        try:
            action()
        finally:
            person.act = plain
        up = sum(all(row) for row in seen)
        self.rows.append(dict(what=label, looks=len(seen), both_guards=up, any_trigger=sum(row[0] or row[1] for row in seen),
                              most=max(pulls, default=None)))
        if want:
            self.stage.expect(seen and up == len(seen), f"{label}: both arms guard in every look ({up} of {len(seen)})")
        else:
            self.stage.expect(seen and not any(map(any, seen)), f"{label}: neither trigger nor guard ({self.rows[-1]})")

    def lift(self):
        self.person.act(.35, **RAISED, fist_l=(.6, .6), fist_r=(.6, .6))
        self.person.act(.40)

    def lower(self):
        self.person.act(.35, l=REST["l"], r=REST["r"], fist_l=(0, 0), fist_r=(0, 0))  # the index fingers leave the triggers too
        self.person.act(.50)


def run_raised_arms(stage):
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    arms = Arms(stage)
    person = arms.person
    try:
        person.act(1)
        for n in (1, 2):
            arms.lift()
            arms.watched(f"raised arms {n}", lambda: person.act(1.2), True)
            if n == 1:
                stage.look("arms-up")
            arms.lower()
            arms.watched(f"lowered arms {n}", lambda: person.act(.6), False, most=0)
        arms.watched("arms that swing on a walk", lambda: person.swing_arms(2), False)
        arms.watched("bent arms in a run", lambda: person.swing_arms(2, rate=1.3, reach=.19, lift=.30), False)
        person.act(.4, walk=(0, 0), l=REST["l"], r=REST["r"])
        arms.watched("a wrist that is read", lambda: person.act(1.2, l=watch((-.02, 1.52, -.33), slant=20)), False)
        arms.lower()
        wait_on_foot(stage, "before_the_step")
        arms.lift()
        stage.expect(dodge_requests(held_flags(stage, stage.ask("arms"))), "both arms guard before the step")
        choice, step = jump_sample(stage, "step_from_raised_arms")
        stage.expect(is_dodge(choice), "the jump out of raised arms is the game's own step")
        stage.until("the player on foot with the arms still up", lambda: (stage.ask("arms").get("held") or {}).get("action") == 1, 5)
        person.act(.4)  # as long as the guard gets after the arms go up
        arms.watched("raised arms after the step", lambda: person.act(.8), True)
        arms.lower()
        stage.expect(quiet(poll(stage, xr=True)), "nothing stays pressed once the arms are down")
        wait_on_foot(stage, "after_the_step")
        plain, motion = jump_again(stage, "jump_after_the_arms")
        stage.expect(not is_dodge(plain) and motion["rise"] > .15, "the next jump is an ordinary one")
        stage.expect(step["travel"] > .12, "the step moves the player")
    finally:
        stage.sim("input clear")
        stage.hands()
