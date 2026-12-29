"""A blow with a crate, told and pressed as the mod does it for a swing at somebody: no scene has an enemy to swing at."""
from cargo_hands import cargo
from human_motion import REST, Person
from melee_evidence import evidence, require_move

TOLD, OUT = .10, .30  # seconds from the start of a swing until the mod knows it for one, and until the hand is there
ON_ITS_WAY_MS = round(1000 * (OUT - TOLD))  # the game itself looks 400 to 450 ms after the crate is there (S016)
WATCH, ENDS = 1.2, 6  # seconds


class Blow:
    def __init__(self, stage):
        self.stage, self.person, self.rows = stage, Person(stage), {}

    def take(self):
        self.person.act(.5, r=REST["r"], fist_r=(0, 0))
        self.stage.ask("arms", "drop")
        self.stage.sim("grip r 1")
        self.stage.pause(2)
        self.person.fist["r"] = (1, 0)
        if not cargo(self.stage)["cargo"]["right"].get("held_id"):
            self.stage.broken("need a piece from the back in the right hand")

    def swing(self, name, start, end):
        """The hand goes from one place to the other and stays there. What the game says until the blow is over."""
        stage, person, seen = self.stage, self.person, {}
        person.act(.6, r=start)
        before, status, felt = evidence(stage), stage.ask("fists", "status")["all"], stage.ask("fists")["touches"][1]

        def watch(t):
            if "told" not in seen:
                if t >= TOLD:
                    seen["told"] = stage.clock()
                    if not stage.ask("fists", "right", "crate").get("ok"):
                        stage.broken("the mod does not know a swing with a crate")
                    stage.ask("fists", "button")
                    stage.sim_sample("btn b press 90")
                return
            after = round(1000 * (stage.clock() - seen["told"]))
            if after < 90:
                stage.ask("fists", "button")  # as the mod says it in each frame of its own press
            seen["touches"] = stage.ask("fists")["touches"][1] - felt
            if seen["touches"]:
                seen.setdefault("touched_ms", after)
            if "looks_from_ms" not in seen and stage.ask("fists", "status")["all"]["looks"] > status["looks"]:
                seen["looks_from_ms"] = after

        person.act(OUT, r=end, watch=watch)
        person.act(WATCH, watch=watch)
        require_move(stage, before, "cargo", "cargo melee")
        stage.until("the blow over by itself", lambda: (stage.ask("arms").get("held") or {}).get("action") == 1, ENDS)
        after = stage.ask("fists", "status")["all"]
        seen.update({key: after[key] - status[key] for key in ("sweeps", "looks", "by_fist", "by_game")}, denied_kind=after.get("denied_kind"))
        self.rows[name] = {key: value for key, value in seen.items() if key != "told"}
        stage.note(crate=self.rows)
        stage.look(name)
        return seen
