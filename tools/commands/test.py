"""test <regex> [dev or asan] builds and runs matching cases in parallel. Use test --list to see the names"""
from contextlib import nullcontext

import machine
import native


def run(names, preset=machine.PRESETS[0]):
    tools, env = machine.toolchain()
    jobs = native.workers(1, env)
    build = native.Build(preset, machine.local_settings(), tools, env)
    with build.lock():
        build.configure()
        cases = build.select("." if names == "--list" else names)
        if names == "--list":
            for name, level in cases.items():
                print(f"{level:4}  {name}")
            return 0
        build.build([f"for_test_{name}" for name in cases])
        with native.alone(build.lab) if "sim" in cases.values() else nullcontext():
            build.run(cases, jobs, names)
    return 0
