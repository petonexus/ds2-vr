"""build the self-contained launcher and player DLL, then save a local zip with both installation paths: package <folder>"""
from pathlib import Path

import machine
import native
import player_package


def run(folder):
    if not Path(folder).is_dir():
        raise machine.Failed(f"{folder} is not a folder")
    tools, env = machine.toolchain()
    native.build_slots(1, env)
    build = native.Build(machine.PRESETS[0], machine.local_settings(), tools, env)
    with build.lock():
        build.configure()
        build.build(["player_launcher", "judge"])
        target, files = player_package.make(folder)
    print(f"[  ok] {target}: {', '.join(sorted(files))}")
    return 0
