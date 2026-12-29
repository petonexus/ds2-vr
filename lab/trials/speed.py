FLOOR = 10  # pairs a second; a guess until the roadmap names a rate


def trial(stage):
    """How many pairs a second the game draws over ten seconds with no picture taken."""
    first, began = stage.ask("vr", "status"), stage.clock()
    slowest = []
    for _ in range(10):
        stage.pause(1)
        slowest.append(stage.ask("vr", "status")["pairs_per_second"])
    last = stage.ask("vr", "status")
    rate = (last["pairs"] - first["pairs"]) / (stage.clock() - began)
    def delta(key):
        return max(0, last.get(key, 0) - first.get(key, 0))
    stage.note(pairs_per_second=round(rate, 1), slowest_second=min(slowest), target_hz=last.get("pair_limit_hz", 0),
               waits=delta("pair_waits"), wait_ms=round(delta("pair_wait_us") / 1000, 1))
    stage.expect(rate >= FLOOR, f"{rate:.1f} pairs a second over ten seconds, at least {FLOOR}")
