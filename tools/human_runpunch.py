"""Punches thrown on the way, on a walk and on both runs: which move the game begins for them, and how soon the player stands."""
import math

from human_melee import GUARD, Bout
from human_run import Runner

GO, FISTS, HIT = (0, 1), dict(fist_l=(1, .9), fist_r=(1, .9)), (.05, 1.42, -.64, *GUARD["r"][3:])
PUSHED, B = 3277, 0x2000  # the tenth of a stick from which the game begins another move, and the button of the blow
FOOT, BLOW, LEANS = 1, 18, .5  # the game's numbers for on foot and in a blow, and the lean from which it refuses one


class Passing:
    def __init__(self, stage):
        self.stage, self.bout, self.runner, self.stops = stage, Bout(stage), Runner(stage), []
        self.person = self.runner.person = self.bout.person
        stage.note(stops=self.stops)

    def action(self):
        return (self.stage.ask("arms").get("held") or {}).get("action")

    # Short ways: slope-2 is level for some 8 m only, and he fell off both ends of it (S117/001).
    def walk(self):
        self.runner.rest("walk", .8, walk=GO)
        self.person.act(.35, l=GUARD["l"], r=GUARD["r"], **FISTS)

    def click(self):
        self.runner.rest("walk", .4, walk=GO)
        self.runner.click("click")
        self.runner.rest("run", .35)
        self.person.act(.35, l=GUARD["l"], r=GUARD["r"], **FISTS)

    def arms(self):
        self.runner.swing("arms", 1.4, walk=GO, **FISTS)  # to where the right hand comes up again

    def punch(self, way):
        """One punch out of `walk`, `click` or `arms`, back over the ground of the last one."""
        self.bout.count(way, 1, lambda: self.blow(way))

    def blow(self, way):
        log, person = dict(what=way, both=False, polls=0, button=False, lean=[]), self.person
        self.stops.append(log)
        self.runner.about()
        getattr(self, way)()
        self.runner.catch_up()
        log.update(runs=bool(self.stage.ask("vr", "status")["running"]), before=self.action())

        def follow(_):
            pad = self.stage.ask("pad", "status")
            pushed, down = math.hypot(pad["lx"], pad["ly"]) > PUSHED, bool(pad["buttons"] & B)
            if down and not log["button"] or not pushed and not log["lean"]:  # as the stick is let go, and as B goes down
                log["lean"].append(self.stage.ask("balance").get("lean"))
            log.update(polls=log["polls"] + 1, both=log["both"] or (pushed and down), button=log["button"] or down)
            if "let_go" not in log and (down or not pushed):
                log["let_go"] = self.runner.catch_up()
        person.act(.30, l=GUARD["l"], r=HIT, watch=follow)
        kept = person.gap, person.step
        person.act(.25, l=GUARD["l"], r=GUARD["r"], watch=follow)
        person.act(.30, walk=(0, 0), watch=follow)
        person.gap, person.step = kept
        self.runner.catch_up()
        log["action"] = self.action()
        log["rise"] = self.runner.rise(log["let_go"]) if "let_go" in log else 0
        log["mps"] = self.runner.speeds(log["let_go"]) if "let_go" in log else []  # the first of them before it

    def verdict(self):
        for log, row in zip(self.stops, self.bout.rows):
            if row.get("skipped"):  # the simulator held the hand and then moved it at once, which is no stroke to the mod
                continue
            leant = max((abs(lean or 0) for lean in log["lean"]), default=0)
            if leant < LEANS and {log["before"], log["action"]} - {FOOT, BLOW}:
                self.stage.unknown(f"he lost the ground, and nobody punches in a fall: {log}")
            if log["runs"] != (log["what"] != "walk"):
                self.stage.unknown(f"the player did not go as he should: {log}")
            self.stage.expect(log["button"], f"B goes down for the punch: {log}")
            self.stage.expect(not log["both"], f"the stick is let go before B: {log}")
            if not log["mps"] or log["mps"][0] < 1:
                self.stage.unknown(f"he stood already, or the stick was never let go: {log}")
        self.bout.verdict(1)
