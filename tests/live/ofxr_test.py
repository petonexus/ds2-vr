"""Exercise the installed 64-bit bridge in the hidden stereo fixture. No tray, registry changes or game."""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import machine
import native
import ofxr
import simulator


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("factor", choices=(2, 3), type=int)
    factor = parser.parse_args().factor
    tools, env = machine.toolchain()
    native.build_slots(1, env)
    build = native.Build("dev", machine.local_settings(), tools, env)
    release = build.lab / "tools/ofxr-bridge"
    app = build.output / "tests/live"
    run = build.output / "simulator" / f"ofxr-{factor}x"
    with build.lock():
        build.configure()
        build.build(["for_test_live_vr_layer"])
        with native.alone(build.lab):
            if ofxr.registered(ofxr.Tray.layer_values()):
                raise machine.Failed("Exit the OFXR tray before using fixed OpticalFlow.")
            runtime = native.headset(build.lab, tools, env)
            simulator.remove(run)
            child = simulator.environment(runtime, run / "xr", env)
            child.update(ofxr.direct_environment(run, release, "fake_game.exe", factor))
            child["XRSIM_HEADSET_CONFIG"] = str(Path(__file__).with_name("small_headset.json").resolve())
            print(f"OpticalFlow {factor}x in {run}", flush=True)
            result = subprocess.run([app / "vr_eyes_test.exe", app / "game/fake_game.exe", app / "mods/vr_eyes_mod.dll",
                                     app / "mods/vr_eyes_refuses.dll", "ofxr", str(factor)],
                                    cwd=app, env=child, timeout=150)
            return result.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (machine.Failed, OSError, subprocess.TimeoutExpired) as error:
        sys.exit(str(error))
