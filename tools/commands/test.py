"""test <regex> [dev or asan] runs matching cases. Use --list for names or --replays for local motion tests"""
from contextlib import nullcontext

import machine
import native


def run(names, preset=machine.PRESETS[0]):
    settings = machine.local_settings()
    if names == "--replays" and not settings.get("replay_dir"):
        raise machine.Failed("set replay_dir in local.toml to a trusted external folder of motion tests")
    tools, env = machine.toolchain()
    jobs = native.workers(1, env)
    build = native.Build(preset, settings, tools, env)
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
