# Not start, which opens the game's menu. Back opens the map, which B closes again.
BUTTONS = "lb rb up down left right x y b ls rs back".split()


def count(stage):
    """The scans the game has started, as its sensor manager counts them."""
    now = stage.ask("scanner")
    now.get("ok") or stage.unknown(f"scanner cannot read the sensor manager: {now.get('why')}")
    return now["scans"]


def closed(stage):
    """Closes any page a tap opened, with B, so the world is free again."""
    for _ in range(4):
        if not stage.ask("menu").get("pages"):
            return
        stage.ask("pad", "b", "120")
        stage.pause(0.8)
    stage.broken(f"a page the taps opened does not close: {stage.ask('menu').get('pages')}")


def trial(stage):
    """Taps each button of the game's own pad, one at a time, and notes which raise the Odradek's scan count. Scene interior."""
    stage.ask("vr", "off", patience=30)
    stage.until("VR off and the pad the game's own",
                lambda: stage.ask("vr", "status")["state"] == "off" and not stage.ask("pad", "status")["xr"], 10)
    stage.pause(1.5)  # a tap right after VR goes off is lost while the game takes its own camera back
    counts, raised = {}, []
    for name in BUTTONS:
        before = count(stage)
        for _ in range(2 if name == "rb" else 1):  # rb toggles the crouch: the second tap stands the player up
            tap = stage.ask("pad", name, "120")  # under 0.4 s, which is what the scan reads as a tap
            tap.get("ok") or stage.broken(f"the game's pad refused a tap of {name}: {tap.get('why')}")
            stage.pause(1.5)  # a scan may take a while to begin
            closed(stage)
        counts[name] = [before, count(stage)]
        if counts[name][1] > before:
            raised.append(name)
    stage.note(counts=counts, raised=raised)
    raised or stage.unknown(f"no tap of any button raised the count of scans: {counts}")
