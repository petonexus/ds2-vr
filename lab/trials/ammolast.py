from ammo_trial import dry_clicks, ammo_on_copy


def trial(stage):
    """On a private copy, hold the last trigger past recoil and check for one magazine-end cue."""
    with ammo_on_copy(stage) as proof:
        start = proof.ready()
        ends = start.get("magazine_ends")
        if type(ends) is not int or not 2 <= start["loaded"] <= 8 or not start["reserve"]:
            stage.unknown("need a short loaded magazine with reserve and a measured magazine-end cue")
        dry = dry_clicks(stage, start)
        stage.context["restore_private_scene"] = True
        for i in range(start["loaded"]):
            last = i + 1 == start["loaded"]
            if last:
                stage.sim("haptics clear")
                applied = (stage.state().get("hapticR") or {}).get("applied")
                if type(applied) is not int:
                    stage.unknown("the right hand does not report haptics")
                proof.pulse_ms = 240
            proof.fire(f"shot_{i + 1}", follow_refill=True)
            after = proof.ready()
            stage.expect(dry_clicks(stage, after) == dry, "a real shot is never a dry click")
            stage.expect(after.get("magazine_ends") == ends + int(last), "only the last shot gives a magazine-end cue")
        felt = stage.state().get("hapticR") or {}
        stage.note(last_haptics={"before": applied, "after": felt, "hold_ms": proof.pulse_ms})
        stage.expect(felt.get("applied", 0) >= applied + 2 and felt.get("peak", 0) > 0,
                     "the right controller received multiple pulses across the last shot")
