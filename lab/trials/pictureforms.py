"""The forms of the picture that the panel compares, changed while the game runs."""
import os

from picture_forms import as_before, run


def trial(stage):
    """Change between both eyes and one eye twenty times, then keep the same view in each form, in turns.
    Open any scene on foot, with DS2VR_OWN_FRAMES=1. With DS2VR_TRIAL_DLL=<ds2vr_mod.dll> today's picture is kept beside that of the
    other build, such as main's."""
    as_before(stage) if os.environ.get("DS2VR_TRIAL_DLL") else run(stage)
