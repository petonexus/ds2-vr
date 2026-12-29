"""walk through a small 3D scene by script and save pictures of both eyes: lab [script, instead of lab/tour.txt]"""
from pathlib import Path

import machine
import native
import simulator


def run(script=machine.ROOT / "lab" / "tour.txt"):
    tools, env = machine.toolchain()
    settings = machine.local_settings()
    native.build_slots(1, env)
    build = native.Build(machine.PRESETS[0], settings, tools, env)
    with build.lock():
        headset = native.headset(build.lab, tools, env)
        build.configure()
        build.build(["lab"])
        folder = machine.new_run("lab")
        machine.step("lab", [build.output / "lab.exe", Path(script).resolve()], machine.ROOT,
                     simulator.environment(headset, folder, env), show=True)
    print(f"[  ok] pictures: {folder}")
    return 0
