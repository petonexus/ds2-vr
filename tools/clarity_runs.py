"""Run a scale bracket or a fixed-scale shader trial with the ordinary clarity witnesses."""
from clarity_measure import ClaritySeries

SCALE_SWEEP = (60, 65, 60, 70, 60, 70, 60, 65, 60)
PQ_SWEEP = (60, 60, 60, 60)


def capture_series(stage, order, *, require_pq=False):
    original = stage.ask("panel")["fit"]
    scale, sharp = "render_scale_percent", "sharpness_percent"

    def set_value(key, value):
        reply = stage.ask("panel", "set", key, str(value))
        stage.expect(reply.get("ok") and reply["fit"][key] == value, f"set {key} to {value}")

    stage.head()
    series = ClaritySeries(stage)
    stage.ask("path", "start")
    try:
        set_value(sharp, 65)
        for i, percent in enumerate(order):
            if i == 0 or percent != order[i - 1]:
                set_value(scale, percent)
            prefix = "filter" if require_pq else "scale"
            series.capture(f"{prefix}{percent}_{i}", percent)
            latest = series.records[-1]
            if require_pq and any((latest[side]["transfer"], latest[side]["format"]) != ("pq_2020", 24)
                                  for side in ("before", "after")):
                stage.unknown("the fixed-scale shader trial needs a verified R10 PQ source")
        stage.note(clarity=series.records)
    finally:
        try:
            set_value(scale, original[scale])
        finally:
            try:
                set_value(sharp, original[sharp])
            finally:
                stage.ask("path", "stop")
