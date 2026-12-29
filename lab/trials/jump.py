def collect(stage, seconds):
    """The body's height for a while, in metres, from the game's own path."""
    frames, end = [], stage.clock() + seconds
    while stage.clock() < end:
        stage.pause(0.2)
        frames += stage.ask("path", str(frames[-1][0] if frames else 0))["frames"]
    heights = [frame[22] for frame in frames if len(frame) > 22]
    if not heights:
        stage.broken("not on foot: the game says nothing of the body's place")
    return heights


def trial(stage):
    """A press of the right stick's click jumps in first person: the body leaves the ground and comes back."""
    stage.until("the head taken", lambda: stage.ask("vr", "status")["first_person"], 15)
    stage.pause(1)  # a press while the view still blends back presses nothing
    stage.ask("path", "start")
    stage.pause(0.4)
    base = max(collect(stage, 0.6))
    stage.sim("click r down")
    stage.pause(0.12)
    stage.sim("click r up")
    after = collect(stage, 1.4)
    stage.ask("path", "stop")
    rise, landed = max(after) - base, after[-1] - base
    stage.note(base=round(base, 2), rise=round(rise, 2), landed=round(landed, 2))
    stage.expect(rise > 0.15, f"the right stick's click lifts the body off the ground: {rise:.2f} m")
    stage.expect(abs(landed) < 0.1, f"the body comes back down: {landed:.2f} m from where it stood")
