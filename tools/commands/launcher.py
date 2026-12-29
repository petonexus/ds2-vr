"""[--tests] offers one play session with an optional review and Detail resolution. Open and close the game in the headset, recording with OBS if asked. Nothing opens until the confirming click."""
import os
import subprocess
import webbrowser
from pathlib import Path

import machine
from launcher import web

# Edge, which comes with Windows: it shows the page as a window of its own, without the browser's bars.
EDGES = tuple(Path(os.environ.get(base, default)) / "Microsoft/Edge/Application/msedge.exe" for base, default in (
    ("ProgramFiles(x86)", r"C:\Program Files (x86)"), ("ProgramFiles", r"C:\Program Files")))


def show(url):
    """Opens the page in a window of Edge's, or in the default browser without Edge."""
    edge = next((path for path in EDGES if path.is_file()), None)
    if edge:
        subprocess.Popen([str(edge), f"--app={url}", "--window-size=1200,880"])
    else:
        webbrowser.open(url)


def run(mode=None):
    if mode not in (None, "--tests"):
        raise machine.Failed("usage: launcher [--tests]")
    settings = machine.local_settings()
    if "lab_dir" not in settings:
        raise machine.Failed("the launcher needs lab_dir in local.toml")
    server = web.make(settings)
    url = f"http://{server.host}/" + ("#tests" if mode == "--tests" else "")
    print(f"launcher at {url}  (Ctrl+C ends it; a game it opened goes on until it is closed)", flush=True)
    show(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0
