import os

from versus import Versus


def trial(stage):
    """The same moves for the mod's own frames (DS2VR_OWN_FRAMES=1) and for OFXR (DS2VR_BENCH_OFXR=3+hybrid), an opening each.
    With DS2VR_VERSUS="old=<dll>;new=<dll>" two builds take turns in one opening."""
    run = Versus(stage)
    try:
        run.everything((os.environ.get("DS2VR_OWN_FRAMES") == "1", bool(os.environ.get("DS2VR_BENCH_OFXR"))))
    finally:
        run.close()
    stage.expect(not any(row["changed"].get("xr_failures") for row in run.rows.values()), "no frame of the headset failed")
