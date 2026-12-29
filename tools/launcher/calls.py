"""The vrdev commands the launcher wraps, run as a person would run them: this Python, from the root of the repository.
Nothing from a request becomes part of a command here: the words are fixed in app.py, and a scene is checked there."""
import json
import os
import subprocess
import sys

import machine
import ofxr

HEIGHTS = {"standard": None, "detail": "2016", "balanced": "1728", "light": "1440"}

APART = subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW  # its own console, which nobody sees


def answer(code, out, err):
    """What a command said, as one dict: the JSON it printed (all of it, or its last line), else {"ok": False, "why": ...} with
    the reason it ended on, in plain words."""
    lines = [line for line in out.strip().splitlines() if line.strip()]
    for text in (out, lines[-1] if lines else ""):
        try:
            found = json.loads(text)
        except ValueError:
            continue
        if isinstance(found, dict):
            return found if found.get("ok") is not None or not code else {**found, "ok": False}
    failed = [line[len("[FAIL] "):] for line in err.splitlines() if line.startswith("[FAIL] ")]
    said = [line.strip() for line in lines + err.splitlines() if line.strip()]
    return {"ok": False, "why": failed[-1] if failed else said[-1] if said else f"the command ended with code {code}"}


class Calls:
    def __init__(self, root=machine.ROOT):
        self.root = root
        self.env = {**os.environ, "PYTHONIOENCODING": "utf-8"}

    def words(self, words):
        return [sys.executable, "-u", str(self.root / "tools" / "vrdev.py"), *words]

    def run(self, *words, timeout=30):
        """One command to its end: its answer."""
        try:
            done = subprocess.run(self.words(words), cwd=self.root, env=self.env, capture_output=True, text=True,
                                  encoding="utf-8", errors="replace", timeout=timeout)
        except subprocess.TimeoutExpired:
            return {"ok": False, "why": f"{' '.join(words)} did not answer in {timeout} s"}
        except OSError as problem:
            return {"ok": False, "why": str(problem)}
        return answer(done.returncode, done.stdout, done.stderr)

    def start(self, *words, log, quality="standard", half_rate=False, advanced_graphics=False, rehearsal_catalog=None,
              own_frames=False, picture=0, triple_72=False):
        """A command that goes on without the launcher: with a console of its own, so that closing this one does not end it,
        and its output in a file, so that the launcher going away does not break it. The process."""
        env = self.env.copy()
        env.pop("DS2VR_REHEARSALS", None)
        if rehearsal_catalog:
            env["DS2VR_REHEARSALS"] = str(rehearsal_catalog)
        # No private layer, inherited experiment or old launcher choice can override this confirmation.
        for name in (ofxr.LAUNCHER_CHOICE, ofxr.FLOW, ofxr.BENCH, "DS2VR_OFXR_TRACKING", "DS2VR_EXPLICIT_OFXR",
                     "DS2VR_EXPLICIT_FOVEA", "OFXR_BRIDGE_PROFILE_DIR", "DS2VR_EYE_HEIGHT", "DS2VR_HALF_RATE",
                     "DS2VR_TRIPLE_72", "DS2VR_ADVANCED_GRAPHICS", "DS2VR_OWN_FRAMES", "DS2VR_ONE_EYE", "DS2VR_OWN_MIDDLE", "DS2VR_PICTURE"):
            env.pop(name, None)
        if own_frames:
            env[ofxr.LAUNCHER_CHOICE] = "0"  # keep checking for a late conflict until VR starts
            env["DS2VR_OWN_FRAMES"] = "1"
            env["DS2VR_PICTURE"] = str(picture)
            if triple_72 is True:
                env["DS2VR_TRIPLE_72"] = "1"  # effective only at 72 Hz, never a request to change the headset rate
        if advanced_graphics:
            env["DS2VR_ADVANCED_GRAPHICS"] = "1"
        if height := HEIGHTS["detail" if own_frames and quality == "standard" else quality]:
            env["DS2VR_EYE_HEIGHT"] = height
        if half_rate:
            env["DS2VR_HALF_RATE"] = "1"
        with open(log, "wb") as out:
            return subprocess.Popen(self.words(words), cwd=self.root, env=env, stdin=subprocess.DEVNULL, stdout=out,
                                    stderr=subprocess.STDOUT, creationflags=APART)
