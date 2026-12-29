"""GPU timestamps from lists recorded in one trial window. The card returns each result 32 lists later."""
from collections import defaultdict

import pair_arrivals


def by_camera(samples):
    """Join only unique camera stamps and pair numbers. Neither clock is rounded to milliseconds."""
    statuses = [vr for _, vr, _ in samples]
    if len({pair_arrivals.session(vr) for vr in statuses}) != 1:
        return {}
    if pair_arrivals.delta([vr.get("pair_load") or {} for vr in statuses], "last_pair") is None:
        return {}
    numbers, stamps = defaultdict(set), defaultdict(set)
    for status in statuses:
        load = status.get("pair_load") or {}
        clocks, last = load.get("draw_qpc") or [], load.get("last_pair")
        if not isinstance(last, int) or len(clocks) != len(load.get("last_pairs") or []):
            continue
        for number, clock in enumerate(clocks, last - len(clocks) + 1):
            if number > 0 and isinstance(clock, int) and clock > 0:
                numbers[clock].add(number)
                stamps[number].add(clock)
    pairs = {item.number: item for item in pair_arrivals.join(statuses)}
    return {clock: pairs[number] for clock, ids in numbers.items() if len(ids) == 1
            for number in ids if len(stamps[number]) == 1 and number in pairs}


class Capture:
    """Stop admitting lists on leaving the block. Ask for the results after the uninstrumented return."""

    def __init__(self, stage):
        self.stage = stage
        self.run = None
        self.error = None

    def __enter__(self):
        start = self.stage.ask("time", "card", "start")
        if start.get("ok") and start.get("capturing") and start.get("run"):
            self.run = start["run"]
        else:
            self.error = start.get("why", "no GPU sample")
        return self

    def __exit__(self, *exc):
        if self.run:
            end = self.stage.ask("time", "card", "stop")
            if not end.get("ok") or end.get("run") != self.run or end.get("capturing"):
                self.error = "GPU window changed"

    def read(self, samples):
        if self.error or not self.run:
            return {}, [self.error or "no GPU sample"]
        report = self.stage.ask("time", "card")
        if not report.get("ok") or report.get("run") != self.run or report.get("capturing"):
            return {}, ["GPU window changed"]
        pairs, why, result = by_camera(samples), [], {}
        for name in ("game", "eyes"):
            window = report.get(name) or {}
            if window.get("run") != self.run:
                why.append(f"{name} window changed")
                continue
            if not window.get("valid"):
                why.append(f"{name} unavailable")
            elif window["valid"] != window.get("issued") or any(window.get(k) != 0 for k in ("pending", "invalid", "missed")):
                why.append(f"{name} incomplete")
            for row in window.get("slowest", []):
                source = pairs.get(row.get("draw_qpc"))
                row["source_pair"] = source.number if source else None
                if source:
                    row.update(source_spacing_us=source.since, source_to_finish_us=source.finished or None)
            result[name] = window
        return result, why
