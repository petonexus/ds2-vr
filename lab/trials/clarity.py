from clarity_measure import ClaritySeries


def trial(stage):
    """Compare actual 60/65/70% DLSS inputs in a still scene with a repeated control, fixed 65% detail and full-size eye pairs."""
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
        for number, percent in enumerate((60, 60, 65, 60, 70, 60)):
            set_value(scale, percent)
            series.capture(f"scale{percent}_{number}", percent)
        stage.note(clarity=series.records)
    finally:
        try:
            set_value(scale, original[scale])
        finally:
            try:
                set_value(sharp, original[sharp])
            finally:
                stage.ask("path", "stop")
