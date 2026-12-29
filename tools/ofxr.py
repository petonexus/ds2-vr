"""OFXR-Bridge. The simulator can use an explicit layer in an isolated test.
For the headset, the player manages the tray, its implicit layer and the external profile.
"""
import configparser
import ctypes
import datetime as dt
import json
import math
import os
import re
import shutil
import subprocess
import time
import winreg
from ctypes import wintypes
from pathlib import Path

import machine
import saves

TRAY = "OFXRBridgeTray.exe"
LAUNCHER_CHOICE = "DS2VR_LAUNCHER_OFXR"  # absent for direct headset sessions
FLOW = "DS2VR_OFXR_FLOW"
BRIDGE = "XR_APILAYER_XRFrameBridge_diagnostic.dll"
FOVEA = "XR_APILAYER_OFXR_foveated.dll"  # the bridge finds its companion by this file name
NVIDIA = ("nvngx.dll_dlssg.dll", "nvngx_dlssg.dll")  # DLSS-G, which the bridge loads from the folder of its own DLL
BENCH = "DS2VR_BENCH_OFXR"  # a route, as `route_of` reads it, then "+log" as wished: the served simulator game gets the private layers
WINDOW = "OFXRBridgeTrayWindow"  # the class of the tray's hidden window, which a close message ends cleanly
LAYERS = r"SOFTWARE\Khronos\OpenXR\1\ApiLayers\Implicit"
NAMES = ("ofxr-bridge", "ofxrbridge", "framebridge")  # what the path of its layer manifest holds, in any release
FRESH = 10  # seconds after which the tray's status file says nothing about now
START = 30  # seconds the tray has to register its layer
EXIT = 15  # seconds it has to take it back and end
DETACHED = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP

# A fresh profile is used only after opting in. Hybrid's multiplier and Auto ceiling both stay at 2x.
# Scale controls optical flow input resolution independently. Existing profiles belong to the player.
PROFILE = """[ofxr]
enabled=1
independent_pacing=1
frame_generation=3
hybrid_backend=0
motion_vectors=1
preset=1
scale=3
frame_multiplier=2
auto_multiplier=0
auto_allow_1x=0
auto_max_multiplier=2
hybrid_depth_search=1
synthetic_camera=1
status_json=1
overlay_enabled=1
hybrid_flow_revision=1
status_json_default_revision=1

[route.hybrid]
motion_vectors=1
preset=1
scale=3
frame_multiplier=2
auto_multiplier=0
auto_allow_1x=0
auto_max_multiplier=2
"""


# DLSS at full quality inside a box on each eye's optical centre, and a lighter DLSS around it. Shares of the eye, except the
# last scale, which is a percentage. The presets are places in OFXR's own list. Read from a profile that OFXR wrote itself.
# No gaze: the Quest 3 has no eye tracking.
FOVEATED = """foveated_enabled=1
foveated_mode=0
foveated_center_width=0.6
foveated_center_height=0.6
foveated_offset_x=0
foveated_offset_y=0
foveated_transition=0.1
foveated_history_guard=0.06
foveated_center_preset=4
foveated_periphery_preset=2
foveated_periphery_scale=50
foveated_debug_box=0
foveated_use_optical_center=1
foveated_swap_eyes=0
foveated_elliptical_mask=0
foveated_nr=0
foveated_synthesis=0
"""


NO_NVIDIA = "DLSS-G needs two files of NVIDIA that come with OFXR: put its whole release in its folder."


class Problem(Exception):
    """Why OFXR could not be turned on or off, in plain words."""


def home(environ=None):
    """This Windows user's OFXR folder, where the tray keeps its settings, profiles and status. None without LOCALAPPDATA."""
    local = (os.environ if environ is None else environ).get("LOCALAPPDATA")
    return Path(local) / "ofxr-bridge" if local else None


# OFXR's generators that the launcher and the trials use: the name of the route, and what the profile says of it.
GENERATORS = {"flow": ("ofxr_fidelityfx", "frame_generation=0\nbackend=0"),
              "hybrid": ("hybrid", "frame_generation=3\nhybrid_backend=0\nhybrid_depth_search=1"),
              "dlssg": ("dlssg", "frame_generation=2")}
AUTO = "auto"  # OFXR picks the multiplier by itself, 2x or 3x


def route_of(choice):
    """The multiplier, the generator and foveation: "3" (OpticalFlow), "3+hybrid" (with the game's motion vectors), "2+fovea" or
    "3+hybrid+fovea". "auto+hybrid" and "auto+dlssg" leave the multiplier to OFXR."""
    factor, *more = choice.split("+")
    fovea = more[-1:] == ["fovea"]
    kind = more[:-1] if fovea else more
    if (factor, *kind) not in (("2",), ("3",), ("2", "hybrid"), ("3", "hybrid"), (AUTO, "hybrid"), (AUTO, "dlssg")):
        raise ValueError(f"{choice!r} is not 2 or 3, with +hybrid for the game's motion vectors, or auto+hybrid or auto+dlssg; "
                         "+fovea after it adds foveation")
    return factor if factor == AUTO else int(factor), kind[0] if kind else "flow", fovea


def private_profile(factor, fovea=False, by="flow"):
    """v1344 OpticalFlow and Hybrid, both FidelityFX and at the same flow size, so that they differ only in the vectors and depth
    that the game gives DLSS, or NVIDIA's DLSS-G. Keep the flat and per-route preferences in sync."""
    if factor not in (2, 3, AUTO):
        raise ValueError("unsupported OFXR multiplier")
    name, generator = GENERATORS[by]
    # Up to 3x on automatic: with 4x allowed it settled there, at 22.5 pairs a second (19 December 2026).
    auto = factor == AUTO
    route = f"""motion_vectors={int(by != "flow")}
preset=1
scale=3
frame_multiplier={2 if by == "dlssg" else 3 if auto else factor}
auto_multiplier={int(auto)}
auto_allow_1x=0
auto_max_multiplier={3 if auto else factor}
"""
    return f"""[ofxr]
enabled=1
independent_pacing=1
pacing_priority=0
pacing_buffer=0
{generator}
ofr_enabled=0
afw_only=0
synthetic_camera=1
overlay_enabled=0
status_json=1
status_json_default_revision=1
hybrid_flow_revision=1
{FOVEATED if fovea else ""}{route}
[route.{name}]
{route}"""


# The layer's own log, for a trial: whether each made-up frame used the game's vectors, its rates and its latency. Without the
# purple mark that it otherwise paints on made-up frames while it logs.
LOGS = """[diagnostics]
logging_enabled=1
synthetic_marker_enabled=0
max_file_mb=64
"""


def direct_environment(run, folder, game, factor, fovea=False, *, by="flow", logs=False):
    """The bridge writes its own INI beside its DLL. Keep that and F10 changes inside this run."""
    profile = private_profile(factor, fovea, by)
    source = Path(folder) / "ofxr"
    if not amd64_dll(source / BRIDGE):
        raise machine.Failed("OFXR needs its 64-bit OpenXR layer.")
    if fovea and not amd64_dll(source / FOVEA):
        raise machine.Failed("OFXR's foveation needs its 64-bit companion layer.")
    if by == "dlssg" and not nvidia(folder):
        raise machine.Failed(NO_NVIDIA)
    private = Path(run).resolve() / "ofxr"
    layer = private / "layer"
    layer.mkdir(parents=True)
    for name, dll in (("XR_APILAYER_OFXRBridge", BRIDGE), *((("XR_APILAYER_OFXR_foveated", FOVEA),) if fovea else ())):
        shutil.copyfile(source / dll, layer / dll)
        manifest = {"file_format_version": "1.0.0", "api_layer": {
            "name": name, "library_path": str(layer / dll), "api_version": "1.0",
            "implementation_version": "1", "description": "OFXR-Bridge for this VR session"}}
        saves.write_atomic(layer / f"{name}.json", json.dumps(manifest))
    for dll in NVIDIA if by == "dlssg" else ():
        shutil.copyfile(source / dll, layer / dll)
    if logs:
        saves.write_atomic(layer / "ofxr_bridge.ini", LOGS)
        profile = profile.replace("[ofxr]", "[ofxr]\ndiagnostics=1", 1)  # it goes over logging_enabled once VR is up
    profiles = private / "Profiles"
    profiles.mkdir()
    saves.write_atomic(profiles / f"{game}.ini", profile)
    return {"OFXR_BRIDGE_PROFILE_DIR": str(private), "XR_API_LAYER_PATH": str(layer), "DS2VR_EXPLICIT_OFXR": "1",
            **({"DS2VR_EXPLICIT_FOVEA": "1"} if fovea else {})}


def bench_environment(run):
    """What the served simulator game gets, so a trial can measure the headset's own route. Nothing unless asked."""
    choice = os.environ.get(BENCH)
    if not choice:
        return {}
    try:
        factor, by, fovea = route_of(choice.removesuffix("+log"))
    except ValueError as problem:
        raise machine.Failed(f"{BENCH}: {problem}; +log at the end adds OFXR's own logs") from None
    if registered(Tray.layer_values()):
        raise machine.Failed("Exit the OFXR tray before using a fixed mode.")
    lab = machine.lab_dir(machine.ROOT, machine.local_settings())
    return direct_environment(run, lab / "tools/ofxr-bridge", machine.game_record()["game"]["exe"], factor, fovea,
                              by=by, logs=choice.endswith("+log"))


def headset_profile(run):
    """The development game uses a temporary Windows profile. An independently running
    layer needs the path to its own profile, never a copy or a route from the launcher."""
    place = None if native_frames_requested() else home()
    return {"OFXR_BRIDGE_PROFILE_DIR": str(place)} if place else {}


def native_frames_requested():
    return os.environ.get(LAUNCHER_CHOICE) == "0" or os.environ.get("DS2VR_OWN_FRAMES") == "1"


def conflict():
    """The tray can turn on while waiting for the bench, building or starting VR."""
    if native_frames_requested() and registered(Tray.layer_values()):
        return "Choose Disable in the OFXR tray and exit OFXR before using Native Framegen."
    return ""


def card(run=None, *, pid=None):
    """First board, in MiB and percent, also watts where available. Keep the CLI fallback on older drivers. With the game's process also what
    Windows says of it: a slow place in the headset then tells whether its memory was pushed off the card, and which engine was busy."""
    if run is None:
        import card_memory
        import gpu_meter
        if (sample := gpu_meter.meter.read()) is not None:
            return sample | {"outside": card_memory.of(pid)} if pid else sample
        run = subprocess.run
    try:
        said = run(["nvidia-smi", "--query-gpu=memory.used,memory.total,utilization.gpu", "--format=csv,noheader,nounits"],
                   capture_output=True, text=True, timeout=5, creationflags=subprocess.CREATE_NO_WINDOW).stdout
        used, total, busy = (int(number) for number in said.splitlines()[0].split(","))
        return {"used_mb": used, "total_mb": total, "busy_percent": busy}
    except (OSError, ValueError, IndexError, subprocess.SubprocessError):
        return None


def rates(place=None, *, pid=None, game="DS2.exe", since=0):
    """The most recent matching session. The tray reports whichever application spoke last."""
    place = place if place is not None else home()
    status = read_status(place / "status.json") if place else None
    session = (status or {}).get("session")
    if not isinstance(session, dict) or status.get("schema", 1) != 1:
        return None
    owner = session.get("pid")
    updated = stamp(status.get("updated"))
    if (type(owner) is not int or owner <= 0 or (pid is not None and owner != pid)
            or str(session.get("process")).casefold() != game.casefold()
            or updated is None or updated < since or not -1 <= time.time() - updated < FRESH):
        return None
    result = {}
    for key in ("multiplier", "app_fps", "output_fps", "display_hz", "latency_ms"):
        value = status.get(key)
        result[key] = value if type(value) in (int, float) and 0 <= value < math.inf else None
    for key in ("generating", "paused"):
        value = status.get(key)
        result[key] = value if type(value) is bool else None
    return result


def manifests(values):
    for path, data, kind in values:
        if (kind == winreg.REG_DWORD and data == 0 and "foveated" not in Path(path).name.casefold()
                and any(name in path.lower() for name in NAMES)):
            yield Path(path)


def registered(values):
    """Whether one of these values of the implicit-layer key, (name, data, type), is an OFXR layer that is turned on: the
    loader reads a DWORD 0 as on."""
    return any(manifests(values))


def amd64_dll(path):
    """The 32-bit and 64-bit packages use exactly the same filename. Read just the PE headers."""
    try:
        with path.open("rb") as f:
            dos = f.read(64)
            if len(dos) != 64 or not dos.startswith(b"MZ"):
                return False
            f.seek(int.from_bytes(dos[60:64], "little"))
            nt = f.read(26)
            return (len(nt) == 26 and nt.startswith(b"PE\0\0\x64\x86") and bool(nt[23] & 0x20)
                    and nt[24:] == b"\x0b\x02")
    except OSError:
        return False


def nvidia(folder):
    """Whether the release in `folder` has the two files of DLSS-G."""
    return all(amd64_dll(Path(folder) / "ofxr" / name) for name in NVIDIA)


def usable(path, started=None):
    """A registration can outlive the file. Inspect the manifest without loading its DLL."""
    owner = re.search(r"manual-(\d+)-", path.name, re.I)
    if started and owner and owner[1] != str(started["pid"]):
        return False
    try:
        layer = json.loads(path.read_text(encoding="utf-8-sig"))["api_layer"]
        library = Path(layer["library_path"])
        name = library.name.casefold()
        title = layer["name"].casefold()
        if (not name.endswith(".dll") or "foveated" in title or "foveated" in name or "x86" in name
                or not any(tag in title for tag in ("ofxr", "framebridge"))
                or not any(tag in name for tag in (*NAMES, "ofxr_bridge"))):
            return False
        disable, enable = layer.get("disable_environment"), layer.get("enable_environment")
        return (not disable or disable not in os.environ) and (not enable or enable in os.environ) and amd64_dll(
            path.parent / library)
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return False


def stamp(text):
    """The time in the status file, as seconds since the epoch, or None."""
    try:
        value = dt.datetime.fromisoformat(str(text).replace("Z", "+00:00"))
        return value.timestamp() if value.tzinfo is not None else None
    except (ValueError, OverflowError, OSError):
        return None


_user = ctypes.WinDLL("user32", use_last_error=True)
_user.FindWindowW.argtypes = (wintypes.LPCWSTR, wintypes.LPCWSTR)
_user.FindWindowW.restype = wintypes.HWND
_user.GetWindowThreadProcessId.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.DWORD))
_user.PostMessageW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
WM_CLOSE = 0x10


def profile_note(path):
    """Read the saved preference, separate from the multiplier the layer reports while running."""
    unknown = "Check the multiplier in OFXR before launching. Use 2x only after testing DLSS alone."
    config = configparser.ConfigParser(interpolation=None, strict=False)
    try:
        config.read_string(path.read_text(encoding="utf-8-sig"))
        sections = {name.casefold(): config[name] for name in config.sections()}
        base = sections.get("ofxr")
        if base is None or base.getint("frame_generation", fallback=None) != 3:
            return unknown
        if not base.getboolean("enabled", fallback=True):
            return "OFXR is disabled in the saved game profile."
        route = sections.get("route.hybrid", base)
        auto = route.getboolean("auto_multiplier", fallback=None)
        if auto is None:
            return unknown
        key = "auto_max_multiplier" if auto else "frame_multiplier"
        factor = route.getint(key, fallback=0)
        if not 2 <= factor <= 6:
            return unknown
        if auto:
            return f"Saved Hybrid profile uses Auto up to {factor}x. To hold 2x, turn off Auto and select 2x in OFXR."
        if factor > 2:
            return f"Saved Hybrid profile requests {factor}x. Select 2x in OFXR before testing."
        return "Saved Hybrid profile requests a fixed 2x."
    except FileNotFoundError:
        return "First use will create a Hybrid profile at a fixed 2x."
    except (OSError, ValueError, configparser.Error):
        return unknown


class Tray:
    """OFXR's tray in `folder`, for the game `game` (its executable's name), keeping its things in `place` (home())."""

    def __init__(self, folder, game, place=None, *, start=START, leave=EXIT):
        self.folder, self.game, self.place = Path(folder), game, place if place is not None else home()
        self.start, self.leave = start, leave
        self.started = None  # {"pid", "created"} of the tray this one started, which it alone may end

    @property
    def program(self):
        return self.folder / TRAY

    @property
    def profile(self):
        return self.place / "Profiles" / f"{self.game}.ini"

    def available(self):
        return self.program.is_file() and self.place is not None

    def direct(self):
        return amd64_dll(self.folder / "ofxr" / BRIDGE)

    def nvidia(self):
        return nvidia(self.folder)

    # --- what Windows says: replaced by a test ------------------------------------------------------------------------

    @staticmethod
    def layer_values():
        """The values of the implicit-layer keys, of this user and of the machine (a tray run as administrator writes there)."""
        found = []
        for hive in (winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE):
            try:
                with winreg.OpenKey(hive, LAYERS) as key:
                    found += [winreg.EnumValue(key, index) for index in range(winreg.QueryInfoKey(key)[1])]
            except OSError:
                continue
        return found

    def running(self):
        return bool(machine.pids([TRAY]))

    def spawn(self):
        """Start the tray, out of this console: {"pid", "created"}."""
        process = subprocess.Popen([str(self.program)], cwd=self.folder, creationflags=DETACHED, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
        return {"pid": process.pid, "created": machine.process_created(process.pid)}

    def ask_to_exit(self, pid):
        """Send the close message to the tray's window when that window is the one of process `pid`: what its Exit does."""
        window = _user.FindWindowW(WINDOW, None)
        owner = wintypes.DWORD()
        if not window or not _user.GetWindowThreadProcessId(window, ctypes.byref(owner)) or owner.value != pid:
            return False
        return bool(_user.PostMessageW(window, WM_CLOSE, 0, 0))

    # --- what the launcher asks ---------------------------------------------------------------------------------------

    def on(self):
        return registered(self.layer_values())

    def look(self, *, pid=None, loaded=None, since=0):
        """What the page shows: whether OFXR is there and on, and, while the tray exports it, the multiplier and frame rates."""
        seen = {"available": self.available(), "on": self.on(), "loaded": loaded, "paused": None,
                "multiplier": None, "generating": None, "game_fps": None, "headset_fps": None, "display_hz": None}
        if seen["available"]:
            seen["profile_note"] = profile_note(self.profile)
            seen["direct"] = self.direct()
        status = rates(self.place, pid=pid, game=self.game, since=since) if self.place and pid and loaded is not False else None
        if status:
            seen.update(multiplier=status["multiplier"], generating=status["generating"], paused=status["paused"],
                        latency_ms=status["latency_ms"],
                        game_fps=status["app_fps"], headset_fps=status["output_fps"], display_hz=status["display_hz"])
        return seen

    def prepare(self):
        """Write this game's profile when it has none: True when written. One that exists is the player's and stays."""
        if self.profile.exists():
            return False
        self.profile.parent.mkdir(parents=True, exist_ok=True)
        saves.write_atomic(self.profile, PROFILE)
        return True

    def turn_on(self):
        """OFXR on for the next game: the profile, then the tray, started here unless one runs, and its layer registered.
        Raises Problem."""
        if not self.available():
            raise Problem(f"OFXR is not in {self.folder}: put the folder of its release there")
        self.prepare()
        profile = configparser.ConfigParser(interpolation=None, strict=False)
        try:
            profile.read_string(self.profile.read_text(encoding="utf-8-sig"))
            section = next((s for s in profile.sections() if s.casefold() == "ofxr"), "ofxr")
            if not profile.getboolean(section, "enabled", fallback=True):
                raise Problem(f"OFXR is disabled in the profile for {self.game}. Enable it in the tray first")
        except (OSError, ValueError, configparser.Error) as why:
            raise Problem(f"OFXR cannot read the profile for {self.game}. Check it in the tray") from why
        if not self.running():
            self.started = self.spawn()
        limit = time.monotonic() + self.start
        while time.monotonic() < limit:
            if self.running() and any(usable(path, self.started) for path in manifests(self.layer_values())):
                return
            time.sleep(0.25)
        raise Problem(f"No usable 64-bit OFXR layer after {self.start} s. Click its icon near the clock and choose Enable. "
                      "Check that the layer manifest and its DLL are present and enabled")

    def release(self):
        """End the tray this one started, which takes its layer back: an empty text, or why it is still on."""
        started = self.started
        if not started or not machine.alive(started.get("pid"), started.get("created")):
            self.started = None
            return ""
        if self.ask_to_exit(started["pid"]):
            limit = time.monotonic() + self.leave
            while time.monotonic() < limit:
                if not machine.alive(started["pid"], started["created"]):
                    self.started = None
                    return ""
                time.sleep(0.25)
        return "OFXR is still on: exit it from its icon near the clock before playing other VR games"


def read_status(path):
    """The tray's status.json, or None. It is replaced at once, never written in place."""
    try:
        found = json.loads(Path(path).read_text(encoding="utf-8"))
        return found if isinstance(found, dict) else None
    except (OSError, ValueError):
        return None
