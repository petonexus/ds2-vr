HAND = {"left": (-0.36, 1.3, 0.03, 0, 45, 0), "right": (0.21, 1.76, -0.28, 0, 45, 0)}  # test pose against the clouds
AWAY = {"left": (-0.3, 0.9, 0.2, 0, 70, 0), "right": (0.3, 0.9, 0.2, 0, 70, 0)}
DONE = "the clouds are traced past the hands"


def says(log, line):
    """The log is one file for every version of a run: only what the newest version wrote counts."""
    return line in log.read_text(encoding="utf-8", errors="replace").rpartition(" is running")[2]


def trial(stage):
    """A hand before the sky leaves no hole in the left eye's clouds: compare both eyes of hand and free by eye. Scene slope-2."""
    log = stage.sim_folder / "profile" / "AppData" / "Local" / "ds2vr" / "ds2vr.log"
    stage.head(pitch=5)
    stage.hands(**HAND)
    stage.pause(1.8)
    if log.exists():  # not in the tests of the trials
        stage.expect(says(log, DONE), f"the log says: {DONE}")
    stage.look("hand", full=True)
    stage.hands(**AWAY)
    stage.pause(1.8)
    stage.look("free", full=True)
    stage.head()
    stage.hands()
