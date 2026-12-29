"""A ride on top of a floating carrier: how the game offers it, how he gets on and off, and what the mod counts meanwhile."""

BESIDE = {(192, 29), (192, 30)}  # a held X lets go of the carrier or takes it along, and that names it
ON_CARRIER = 29                  # a click of the right stick gets on, and off again


class CarrierRide:
    def __init__(self, stage):
        self.stage, self.rows = stage, []
        stage.note(carrier_ride=self.rows)

    def seen(self, what):
        """`kept` counts how often the game wanted to fade the carrier, `body` how often it wanted him as a shadow only."""
        inputs, status = self.stage.ask("arms", "inputs"), self.stage.ask("vr", "status")
        fade = status.get("vehicle_fade") or {}
        offers = [(row.get("function"), row.get("key")) for row in inputs.get("offers") or () if not row.get("disabled")]
        self.rows.append(dict(what=what, action=inputs.get("action"), offers=offers, eyes=status.get("state") == "eyes",
                              body=fade.get("body_kept", 0), kept=(fade.get("carrier") or {}).get("kept", 0), carrier=fade.get("carrier")))
        return self.rows[-1]

    def click(self):
        self.stage.sim("click r down")
        self.stage.pause(.18)
        self.stage.sim("click r up")

    def find(self):
        for yaw, pitch in ((yaw, pitch) for pitch in (-23, -50) for yaw in (180, -90, 90, 0)):
            self.stage.head(yaw=yaw, pitch=pitch)
            self.stage.pause(.6)
            if BESIDE & set(self.seen(f"looks {yaw} {pitch}")["offers"]):
                return
        self.stage.unknown("no floating carrier is offered from here")

    def get_on(self):
        self.click()
        self.stage.until("him to stand on the carrier", lambda: self.seen("getting on")["action"] == ON_CARRIER, 6)

    def get_off(self):
        for leave in (self.click, lambda: self.stage.press("b", 180), lambda: self.stage.press("x", 180)):
            if not self.rows or self.seen("leaving")["action"] != ON_CARRIER:
                break
            leave()
            self.stage.pause(2.5)
