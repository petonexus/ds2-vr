import sys

sys.path.insert(0, "tools")
from crate_blow import ON_ITS_WAY_MS, Blow  # noqa: E402


def trial(stage):
    """The mod looks for somebody while a swung crate is on its way, and a swing in the air touches nothing. Slope-2.
    With crate.blow at 0 it looks for nobody.
    A hit needs his headset: no scene has an enemy, and the game counts no loose crate and no motorcycle (20261225, T27)."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    blow = Blow(stage)
    try:
        for name, start, end in (("ahead", (.30, 1.25, -.15, 0, 0, 0), (.25, 1.35, -.62, 0, 0, 0)),
                                 ("across", (.55, 1.30, -.25, 0, 0, 0), (-.05, 1.20, -.50, 0, 0, 0))):
            blow.take()
            air = blow.swing(name, start, end)
            stage.expect(air["looks"] and not air["touches"], f"a swing in the air looks for somebody and touches nothing: {air}")
            stage.expect(air["looks_from_ms"] <= ON_ITS_WAY_MS, f"it looks while the crate is on its way, not {air['looks_from_ms']} ms later")
        stage.ask("set", "crate.blow", "0")
        blow.take()
        alone = blow.swing("alone", (.30, 1.25, -.15, 0, 0, 0), (.25, 1.35, -.62, 0, 0, 0))
        stage.expect(not alone["looks"] and not alone["sweeps"], f"switched off, the blow with a crate is left to the game: {alone}")
    finally:
        stage.ask("set", "crate.blow", "1")
        stage.sim("input clear")
        stage.hands()
