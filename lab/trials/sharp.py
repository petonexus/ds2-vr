def trial(stage):
    """How sharp each eye's picture is at rest: three full-size pairs, a second apart, for the judge's sharp_* metrics."""
    stage.head()
    for number in (1, 2, 3):
        stage.pause(2 if number == 1 else 1)  # DLSS builds its picture over frames: the first look waits for it to settle
        stage.look(f"still{number}", full=True)  # the numbers are of pixels: only the same size compares with another run
    now = stage.ask("vr", "status")
    stage.note(pairs=now["pairs"], pairs_per_second=now["pairs_per_second"])
