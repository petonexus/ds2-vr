"""xr-sim: an OpenXR runtime without a headset, built from a pinned commit plus our patch.

The patch lets it save pictures of a Direct3D 12 app, wait between frames with a precise timer and say how each controller
vibrates (hapticL and hapticR in state.json). One copy lives in the lab folder and is shared by every checkout. Programs
choose it through environment(); the machine's OpenXR runtime is never changed.
"""
import ctypes
import hashlib
import json
import os
import shutil
import stat
import subprocess
import winreg
from pathlib import Path

URL = "https://github.com/phunkaeg/xr-sim.git"
COMMIT = "435fc3bd63088afeba07e2c524b6cd68d194642e"
PATCH = Path(__file__).with_name("xr-sim.patch")


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def home(lab, patch=PATCH):
    """One folder per commit and patch, so a new patch never reuses an old build."""
    return Path(lab).resolve() / "xr-sim" / f"{COMMIT[:8]}-{sha256(patch)[:8]}"


def runtime_dll(folder):
    return folder / "build" / "bin" / "xrsim.dll"


def manifest(folder):
    return folder / "xr-sim.json"


def built_dll_matches(folder):
    try:
        return json.loads((folder / "ready.json").read_text(encoding="utf-8"))["dll"] == sha256(runtime_dll(folder))
    except (OSError, ValueError, KeyError, TypeError):
        return False


def is_ready(folder):
    """Check both the built DLL and the manifest the loader will use."""
    try:
        path = manifest(folder)
        data = json.loads(path.read_text(encoding="utf-8"))
        library = Path(data["runtime"]["library_path"])
        if not library.is_absolute() and (library.anchor or library.parent == Path(".")):
            return False  # an anchored relative path or a bare DLL name is not a manifest-relative path
        return (data["file_format_version"] == "1.0.0"
                and (path.parent / library).resolve() == runtime_dll(folder).resolve()
                and built_dll_matches(folder))
    except (OSError, ValueError, KeyError, TypeError):
        return False


def write_manifest(folder):
    # CI can restore a DLL that was built under a different absolute workspace.
    path = manifest(folder)
    data = {"file_format_version": "1.0.0", "runtime": {
        "name": "xr-sim", "library_path": str(runtime_dll(folder).resolve())}}
    try:
        if json.loads(path.read_text(encoding="utf-8")) == data:
            return
    except (OSError, ValueError):
        pass
    temporary = path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(data, indent=2), encoding="utf-8")
    temporary.replace(path)


def installed_layers():
    """Manifests of the OpenXR layers that other software adds to every VR program on this machine."""
    found = []
    for hive in (winreg.HKEY_LOCAL_MACHINE, winreg.HKEY_CURRENT_USER):
        try:
            key = winreg.OpenKey(hive, r"SOFTWARE\Khronos\OpenXR\1\ApiLayers\Implicit")
        except OSError:
            continue
        with key:
            found += [Path(winreg.EnumValue(key, index)[0]) for index in range(winreg.QueryInfoKey(key)[1])]
    return found


def layers_off(manifests):
    """The variables that keep those layers out of one process, each by the switch its own manifest names."""
    switches = {}
    for path in manifests:
        try:
            switch = json.loads(path.read_text(encoding="utf-8-sig"))["api_layer"].get("disable_environment")
        except (OSError, ValueError, KeyError):
            continue  # the loader skips a manifest it cannot read, too
        if switch:
            switches[switch] = "1"
    return switches


def environment(folder, run_dir, base=None, layers=None):
    """The variables that make one child process use the simulator alone and keep its state and pictures in run_dir."""
    return {**(os.environ if base is None else base), **layers_off(installed_layers() if layers is None else layers),
            "XR_RUNTIME_JSON": str(manifest(folder).resolve()), "XRSIM_DIR": str(Path(run_dir).resolve())}


def is_ignored(folder, elevated=None, machine_runtime=None):
    """OpenXR does not listen to XR_RUNTIME_JSON in an administrator's program; only the machine's own runtime counts."""
    if elevated is None:
        elevated = bool(ctypes.windll.shell32.IsUserAnAdmin())
    if machine_runtime is None:
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Khronos\OpenXR\1") as key:
                machine_runtime = winreg.QueryValueEx(key, "ActiveRuntime")[0]
        except OSError:
            machine_runtime = ""
    return elevated and Path(machine_runtime).resolve() != manifest(folder).resolve()


def extended_path(folder):
    """A short test directory can contain shader cache files beyond MAX_PATH. Do not resolve links."""
    if os.name != "nt":
        return Path(folder)
    name = os.path.abspath(folder)
    if name.startswith(("\\\\?\\", "\\\\.\\")):
        return Path(name)
    return Path("\\\\?\\UNC\\" + name[2:] if name.startswith("\\\\") else "\\\\?\\" + name)


def remove(folder):
    def writable(function, path, _error):
        os.chmod(path, stat.S_IWRITE)  # Git marks its objects read-only
        function(path)

    folder = extended_path(folder)
    if folder.exists():
        shutil.rmtree(folder, onexc=writable)


def prepare(lab, tools, env, step):
    """Build the simulator unless it is ready, and return its folder."""
    folder = home(lab)
    if built_dll_matches(folder):
        write_manifest(folder)
        return folder
    remove(folder)  # whatever an interrupted build left
    folder.mkdir(parents=True)
    source, build = folder / "src", folder / "build"
    step("simulator: download", ["git", "-c", "core.autocrlf=false", "clone", "--quiet", "--no-checkout", URL, source],
         folder)
    step("simulator: pinned commit", ["git", "-c", "core.autocrlf=false", "-c", "advice.detachedHead=false", "checkout",
                                      "--quiet", COMMIT], source)
    step("simulator: patch", ["git", "apply", "--whitespace=nowarn", PATCH], source)
    step("simulator: configure", [tools["cmake"], "-S", source, "-B", build, "-G", "Ninja",
                                  "-DCMAKE_BUILD_TYPE=RelWithDebInfo", f"-DCMAKE_MAKE_PROGRAM={tools['ninja']}"],
         folder, env)
    step("simulator: build", [tools["cmake"], "--build", build], folder, env)
    write_manifest(folder)
    (folder / "ready.json").write_text(json.dumps({"commit": COMMIT, "dll": sha256(runtime_dll(folder))}),
                                       encoding="utf-8")
    return folder


def has_gpu(env):
    """Whether Windows reports a display adapter that is not its software one."""
    out = subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                          "(Get-CimInstance Win32_VideoController).PNPDeviceID"],
                         capture_output=True, text=True, env=env).stdout
    return any(line.strip().upper().startswith("PCI\\") for line in out.splitlines())


def prove(folder, env, step):
    """Run xr-sim's own D3D12 proofs: known poses in, the expected picture of each eye out, and no frame lost."""
    step("simulator: tilted panels", [folder / "build" / "bin" / "xrsim_compositor_probe.exe"], folder, env)
    probe = folder / "build" / "bin" / "xrsim_d3d12_capture_probe.exe"
    proofs = {"poses of both eyes, software": [], "layers, software": ["alpha", "--driver", "warp"]}
    if has_gpu(env):
        proofs["layers, graphics card"] = ["alpha", "--driver", "hardware"]
    out = folder / "proof"
    for name, options in proofs.items():
        remove(out)  # the probe refuses to write over old pictures
        step(f"simulator: {name}", [probe, runtime_dll(folder), out, *options], folder, env)
    remove(out)
