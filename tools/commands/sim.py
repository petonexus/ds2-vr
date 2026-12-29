"""build the headset simulator once and prove it saves pictures of both eyes"""
import machine
import simulator


def run():
    tools, env = machine.toolchain()
    lab = machine.lab_dir(machine.ROOT, machine.local_settings())
    with machine.exclusive(lab / "xr-sim.lock"):
        folder = simulator.prepare(lab, tools, env, machine.step)
        simulator.prove(folder, env, machine.step)
    print(f"[  ok] simulator ready: {folder}")
    return 0
