"""compile just the development mod and its dependencies in the lab: build [dev or asan]"""
import machine
import native


def run(preset=machine.PRESETS[0]):
    tools, env = machine.toolchain()
    native.build_slots(1, env)
    build = native.Build(preset, machine.local_settings(), tools, env)
    with build.lock():
        build.configure()
        build.build(["mod_dll"])
    return 0
