"""What every vrdev command needs: the settings of this machine, the toolchain, the builds and the steps they print."""
import contextlib
import ctypes
import datetime as dt
import hashlib
import json
import msvcrt
import os
import re
import shutil
import subprocess
import sys
import time
import tomllib
import _winapi
import winreg
from ctypes import wintypes
from pathlib import Path

import simulator

ROOT = Path(__file__).resolve().parents[1]
PRESETS = ("dev", "asan")  # what players run, and the same code watched for memory errors
EVIDENCE_CAP = 20 * 1024**3
LOW_DISK = 50 * 1024**3


class Failed(Exception):
    """A step failed; the message is for the person running the command."""


def game_record(root=ROOT):
    return tomllib.loads((Path(root) / "game.toml").read_text(encoding="utf-8"))


def main_checkout(root):
    """The checkout that owns the Git folder: `root` itself, or the one a worktree came from."""
    try:
        out = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=root,
                             capture_output=True, text=True, encoding="utf-8", check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return Path(root)
    return Path(out).parent


def local_settings(root=ROOT):
    file = Path(root) / "local.toml"
    if not file.is_file():
        file = main_checkout(root) / "local.toml"
    return tomllib.loads(file.read_text(encoding="utf-8")) if file.is_file() else {}


def lab_dir(root, settings):
    """The shared lab of this machine, or build/ in the checkout when there is none."""
    return Path(settings["lab_dir"]) if "lab_dir" in settings else Path(root).resolve() / "build"


def build_dir(root, settings):
    """One folder per checkout, because the lab is shared. Each preset gets a folder inside."""
    root = Path(root).resolve()
    tag = hashlib.sha256(str(root).lower().encode()).hexdigest()[:8]
    return lab_dir(root, settings) / "build" / f"{root.name}-{tag}"


def link_build(root, folder):
    """Make <checkout>/build, a junction to the checkout's build folder in the lab. Seen from there the sources are ../../src in
    every checkout, so ccache can give one of them what another has compiled. The link stands in the checkout, not in the
    build folder: whoever deletes a build must never reach the sources through it."""
    link = Path(root).resolve() / "build"
    if folder.is_relative_to(link.parent):
        return  # no lab: the builds are inside the checkout already
    folder.mkdir(parents=True, exist_ok=True)
    if link.is_junction() and link.resolve() != folder.resolve():
        link.rmdir()  # only the link goes: the checkout was moved, or its build folder was deleted
    if link.exists():
        if not link.is_junction():
            print(f"[warn] {link} is in the way: this checkout shares no compiled files with the others", file=sys.stderr)
        return
    _winapi.CreateJunction(str(folder), str(link))


def compile_dir(root, settings):
    """build_dir as the build tools must be given it: through the link in the checkout, when there is one."""
    folder, link = build_dir(root, settings), Path(root).resolve() / "build"
    return link if link.is_junction() and link.resolve() == folder.resolve() else folder


# --- toolchain -------------------------------------------------------------------------------------------------------

def visual_studio():
    base = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    vswhere = Path(base) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if not vswhere.is_file():
        return None
    out = subprocess.run([vswhere, "-latest", "-products", "*", "-property", "installationPath", "-utf8", "-requires",
                          "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"],
                         capture_output=True, text=True, encoding="utf-8").stdout.strip()
    return Path(out.splitlines()[0]) if out else None


def build_tools(vs):
    """cmake, ctest and ninja: from PATH, else the copies inside Visual Studio."""
    bundled = vs / "Common7/IDE/CommonExtensions/Microsoft/CMake" if vs else None
    folders = {"cmake": "CMake/bin", "ctest": "CMake/bin", "ninja": "Ninja"}
    found = {}
    for name, folder in folders.items():
        inside = bundled / folder / f"{name}.exe" if bundled else None
        found[name] = shutil.which(name) or (str(inside) if inside and inside.is_file() else None)
    return found


def compiler_environment(vs):
    vcvars = vs / "VC/Auxiliary/Build/vcvars64.bat"
    out = subprocess.run(f'"{vcvars}" >nul && set', shell=True, capture_output=True, text=True,
                         encoding="oem", env={**os.environ, "VSCMD_SKIP_SENDTELEMETRY": "1"})
    if out.returncode:
        raise Failed(f"{vcvars} failed:\n{out.stdout}{out.stderr}")
    env = dict(line.split("=", 1) for line in out.stdout.splitlines() if "=" in line[1:])
    env["VSLANG"] = "1033"  # English messages on every machine
    return env


# --- machine state ---------------------------------------------------------------------------------------------------

def identify_exe(path, record):
    """The version in game.toml whose size and hash match, or None."""
    size = path.stat().st_size
    candidates = [build for build in record["build"] if build["size"] == size]
    if not candidates:
        return None
    with path.open("rb") as file:
        digest = hashlib.file_digest(file, "sha256").hexdigest()
    return next((build["version"] for build in candidates if build["sha256"] == digest), None)


def lock_holder(path, now=None):
    """Who holds the screen and until when, or None when it is free. A lock that cannot be read counts as held."""
    path = Path(path)
    if not path.exists():
        return None
    try:
        owner, end = path.read_text(encoding="utf-8").split()
        end = int(end)
    except (OSError, ValueError):
        return "unknown (unreadable lock)", None
    return (owner, end) if end > (time.time() if now is None else now) else None


def reservation_id(path):
    """Identify the exact shared reservation without changing it."""
    path = Path(path)
    stamp = f"{path.resolve()}:{path.stat().st_mtime_ns}:".encode("utf-8")
    return hashlib.sha256(stamp + path.read_bytes()).hexdigest()


def first_release(path, approval):
    """A release by the owner of this reservation is for one first run only. Other tools still see the hold."""
    held = lock_holder(path)
    return (held is not None and held[0] == "MARCO" and held[1] is not None and
            isinstance(approval, dict) and approval.get("first") is True and not approval.get("reopens") and
            isinstance(approval.get("words"), str) and approval["words"].strip() != "" and
            type(approval.get("end")) in (float, int) and 0 < approval["end"] - time.time() <= 1800 and
            approval.get("reservation") == reservation_id(path))


def open_release(path, approval):
    """One interactive run during the owner's hold, never a queue or a retry."""
    held = lock_holder(path)
    now = time.time()
    return (held is not None and held[0] == "MARCO" and held[1] is not None and
            approval.get("open_only") is True and not approval.get("first") and not approval.get("reopens") and
            isinstance(approval.get("words"), str) and bool(approval["words"].strip()) and
            type(approval.get("end")) in (float, int) and now < approval["end"] <= min(held[1], now + 7 * 3600) and
            approval.get("reservation") == reservation_id(path))


# --- the standing permission and the owner's view of the machine -----------------------------------------------------

OWNER = "DS2VR"  # what the owner writes in the screen lock while its game is open
STANDING = "standing.json"
OWNS = ("owner", "run", "child")  # what the owner adds to the standing record in active.json


def standing_record(words, until=None, *, game_offline=False):
    """Validate a simulator grant before any change to the running owner's record."""
    token = words.strip().casefold()
    if not token or token in ("off", "status", "help", "/?") or token.startswith("-"):
        raise Failed("give Marco's exact words, or off")
    date = dt.date.today().isoformat()
    if until is None:
        if game_offline:
            raise Failed("the game's offline setting needs a simulator deadline")
        return {"words": words, "date": date}
    end = dt.datetime.fromisoformat(until)
    if end.tzinfo is None or end.timestamp() <= time.time():
        raise Failed("give a future simulator deadline with time zone")
    return {"temporary_words": words, "date": date, "until": end.timestamp()} | ({"game_offline": True} if game_offline else {})


def standing(lab):
    """Check the time on every read, including the running owner's watch."""
    try:
        record = json.loads((Path(lab) / STANDING).read_text(encoding="utf-8"))
        timed = "until" in record or "temporary_words" in record
        words, day = record["temporary_words" if timed else "words"], record["date"]
    except (OSError, ValueError, KeyError, TypeError):
        raise Failed("no standing permission from Marco (game standing \"<his words>\")") from None
    if not (isinstance(words, str) and words.strip() and isinstance(day, str) and re.fullmatch(r"\d{4}-\d{2}-\d{2}", day)):
        raise Failed("standing.json needs Marco's words and the day he gave them")
    if "game_offline" in record and (not timed or record["game_offline"] is not True):
        raise Failed("invalid offline simulator permission")
    if timed:
        until = record.get("until")
        if "words" in record or type(until) not in (int, float) or not 0 < until < 253402300800:
            raise Failed("invalid simulator permission deadline")
        if time.time() >= until:
            raise Failed("simulator permission expired")
        return {"words": words, "date": day, "until": until} | ({"game_offline": True} if "game_offline" in record else {})
    return {"words": words, "date": day}


def standing_release(lab, lock, approval=None):
    """The standing record, while it stands and the screen is free, Marco's own or the owner's: another holder wins.
    With an approval (what active.json says) it must be this same permission."""
    record = {**standing(lab), "standing": True}
    if approval is not None and {k: v for k, v in approval.items() if k not in OWNS} != record:
        raise Failed("the standing permission changed")
    held = lock_holder(lock)
    if held and held[0] not in ("MARCO", OWNER):
        raise Failed("screen held by " + held[0])
    return record


_kernel = ctypes.WinDLL("kernel32", use_last_error=True)
_kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
_kernel.OpenProcess.restype = wintypes.HANDLE
_kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
_kernel.GetProcessTimes.argtypes = (wintypes.HANDLE, *[ctypes.POINTER(ctypes.c_uint64)] * 4)
_kernel.GetExitCodeProcess.argtypes = (wintypes.HANDLE, wintypes.LPDWORD)
_kernel.TerminateProcess.argtypes = (wintypes.HANDLE, wintypes.UINT)
_kernel.QueryFullProcessImageNameW.argtypes = (wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, wintypes.LPDWORD)
_kernel.CreateToolhelp32Snapshot.argtypes = (wintypes.DWORD, wintypes.DWORD)
_kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
INVALID_HANDLE = ctypes.c_void_p(-1).value


class _Entry(ctypes.Structure):  # PROCESSENTRY32W
    _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD), ("heap", ctypes.c_size_t),
                ("module", wintypes.DWORD), ("threads", wintypes.DWORD), ("parent", wintypes.DWORD),
                ("priority", ctypes.c_long), ("flags", wintypes.DWORD), ("exe", ctypes.c_wchar * 260)]


_kernel.Process32FirstW.argtypes = _kernel.Process32NextW.argtypes = (wintypes.HANDLE, ctypes.POINTER(_Entry))


def process_created(pid):
    """When Windows made this process, in its own units, or None when it does not run. A reused number has another time."""
    handle = _kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return None
    try:
        times, code = [ctypes.c_uint64() for _ in range(4)], wintypes.DWORD()
        if not (_kernel.GetProcessTimes(handle, *map(ctypes.byref, times)) and
                _kernel.GetExitCodeProcess(handle, ctypes.byref(code))) or code.value != 259:  # STILL_ACTIVE
            return None
        return times[0].value
    finally:
        _kernel.CloseHandle(handle)


def alive(pid, created):
    return type(pid) is int and type(created) is int and process_created(pid) == created


def program(pid):
    """The file that this process runs, or None when Windows does not say."""
    handle = _kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return None
    try:
        name, size = ctypes.create_unicode_buffer(32768), wintypes.DWORD(32768)
        return Path(name.value) if _kernel.QueryFullProcessImageNameW(handle, 0, name, ctypes.byref(size)) else None
    finally:
        _kernel.CloseHandle(handle)


def stop_process(pid, created):
    """End a process that is still the one we know by number and creation time. The last resort for a game we started."""
    handle = _kernel.OpenProcess(0x1, False, pid) if alive(pid, created) else None  # PROCESS_TERMINATE
    if handle:
        try:
            _kernel.TerminateProcess(handle, 1)
        finally:
            _kernel.CloseHandle(handle)


def pids(names):
    """The numbers of the running programs with one of these names."""
    return list(parents(names))


def parents(names):
    """{number: the number of the program that started it} of the running programs with one of these names. One snapshot, so
    nothing is started to ask."""
    wanted = {name.lower() for name in names}
    snapshot = _kernel.CreateToolhelp32Snapshot(0x2, 0)  # TH32CS_SNAPPROCESS
    if snapshot in (None, INVALID_HANDLE):
        raise Failed("cannot list the running programs")
    found, entry = {}, _Entry(size=ctypes.sizeof(_Entry))
    try:
        more = _kernel.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.exe.lower() in wanted:
                found[entry.pid] = entry.parent
            more = _kernel.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        _kernel.CloseHandle(snapshot)
    return found


class _Memory(ctypes.Structure):  # MEMORYSTATUSEX
    _fields_ = [("size", wintypes.DWORD), ("load", wintypes.DWORD),
                *((name, ctypes.c_uint64) for name in ("ram", "free", "limit", "left", "virtual", "unused", "extended"))]


def room():
    """(left, all): the bytes Windows can still promise to programs. One that is refused memory often just ends."""
    memory = _Memory(size=ctypes.sizeof(_Memory))
    _kernel.GlobalMemoryStatusEx(ctypes.byref(memory))
    return memory.left, memory.limit


def steam_app():
    """The Steam app that runs now, 0 for none. Read from the registry, never written."""
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            return int(winreg.QueryValueEx(key, "RunningAppID")[0])
    except (OSError, ValueError, TypeError):
        raise Failed("cannot tell which Steam game is running") from None


def graphics(record):
    """What the game keeps under its graphics key for this Windows user, read only: {name: [type, value]}. None when the key
    is not there. The desktop options are the player's, so a run must leave every value as it was."""
    path = rf"Software\KOJIMA PRODUCTIONS\{record['game']['install_folder']}\Graphics"

    def read(key, prefix):
        found = {}
        for index in range(winreg.QueryInfoKey(key)[1]):
            name, value, kind = winreg.EnumValue(key, index)
            found[prefix + name] = [kind, value.hex() if isinstance(value, bytes) else value]
        for index in range(winreg.QueryInfoKey(key)[0]):
            name = winreg.EnumKey(key, index)
            with winreg.OpenKey(key, name) as inner:
                found.update(read(inner, f"{prefix}{name}\\"))
        return found

    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            return read(key, "")
    except FileNotFoundError:
        return None


def running(processes):
    """Which of these programs run now. Asked of the process list itself: tasklist can stall for minutes on a busy PC."""
    return [name for name in processes if pids([name])]


def folder_size(path):
    return sum(file.stat().st_size for file in Path(path).rglob("*") if file.is_file())


def gib(count):
    return f"{count / 1024**3:,.1f} GB"


# --- steps and builds -------------------------------------------------------------------------------------------------

def step(name, command, cwd, env=None, show=False):
    started = time.monotonic()
    result = subprocess.run([str(part) for part in command], cwd=cwd, env=env, text=True, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        # Without the lines of a build that only count what went well.
        told = [line for line in result.stdout.splitlines() if not re.match(r"\[\d+/\d+\] (Building|Linking|Generating)", line)]
        raise Failed(f"{name} failed:\n" + "\n".join(told))
    print(f"[  ok] {name} ({time.monotonic() - started:.1f}s)")
    if show:
        print(result.stdout.rstrip())


def check_header_tracking(output):
    """Ninja learns which headers a file uses from the compiler's messages. In another language it can miss them all,
    and a changed header would then pass the tests without being built."""
    rules = (output / "CMakeFiles" / "rules.ninja").read_bytes()
    if b"msvc_deps_prefix = Note: including file:" not in rules:
        raise Failed(f"changes to headers would go unnoticed in {output}. Delete that folder and try again; if this "
                     "comes back, add the English language pack in the Visual Studio Installer")


def remembered_environment(vs, ask=None):
    """The compiler's environment without asking Visual Studio again, which takes seconds. What it changes is kept beside
    the builds, and asked anew when a compiler or a Windows SDK comes or goes, or the kept file cannot be read."""
    kits = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Windows Kits" / "10" / "Include"
    key = [str(vs)] + [sorted(path.name for path in folder.iterdir()) if folder.is_dir() else []
                       for folder in (Path(vs) / "VC" / "Tools" / "MSVC", kits)]
    kept = build_dir(ROOT, local_settings()) / "compiler.json"
    base = {name.upper(): value for name, value in os.environ.items()}
    try:
        stored = json.loads(kept.read_text(encoding="utf-8"))
        if stored["key"] == key and stored["path"] == base.get("PATH"):
            return {**base, **stored["changes"]}
    except (OSError, ValueError, KeyError, TypeError):
        pass
    env = {name.upper(): value for name, value in (ask or compiler_environment)(vs).items()}
    changes = {name: value for name, value in env.items() if base.get(name) != value}
    kept.parent.mkdir(parents=True, exist_ok=True)
    kept.write_text(json.dumps({"key": key, "path": base.get("PATH"), "changes": changes}), encoding="utf-8")
    return env


def compiler_cache(settings, env):
    """Use the lab's optional ccache without overriding a launcher supplied by the caller. Every checkout finds what another
    has compiled: ccache writes the paths inside the checkout as seen from the build folder, and leaves that folder's own
    name out of what it compares."""
    launchers = ("CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER")
    exe = Path(settings.get("ccache", ""))
    if not exe.is_absolute() or not exe.is_file() or any(key in env for key in launchers):
        return
    for key in launchers:
        env[key] = exe.as_posix()
    # Not lab_dir/ccache: checkouts from before 26 December 2026 cut that one to 512 MB at every compilation.
    env.update(CCACHE_DIR=str(lab_dir(ROOT, settings) / "ccache-shared"), CCACHE_MAXSIZE="20G",
               CCACHE_COMPILERCHECK="content", CCACHE_DEPEND="1", CCACHE_BASEDIR=str(ROOT), CCACHE_NOHASHDIR="1",
               CCACHE_IGNOREOPTIONS="/d1trimfile:*")
    link_build(ROOT, build_dir(ROOT, settings))


def toolchain():
    """cmake, ctest and ninja, and the environment that finds the x64 compiler."""
    vs = visual_studio()
    tools = build_tools(vs)
    if not vs or not all(tools.values()):
        raise Failed("no C++ toolchain; run python tools/vrdev.py doctor")
    settings = local_settings()
    with exclusive(build_dir(ROOT, settings) / "compiler.lock"):
        env = remembered_environment(vs)
        compiler_cache(settings, env)
    return tools, env


def new_run(kind, *, source=None):
    """An empty folder for the evidence of one run. Keeps the ten newest of its kind, those with a keep mark
    and every session in the headset, which nobody can run again."""
    folder = lab_dir(ROOT, local_settings()) / "evidence" / kind
    folder.mkdir(parents=True, exist_ok=True)
    # Recovery and the launcher rely on second-resolution names. A fast reopen can fall
    # in the same second. Never share its predecessor's private profile or audit.
    for attempt in range(3):
        now = dt.datetime.now()
        run = folder / f"{now:%Y%m%d-%H%M%S}"
        try:
            run.mkdir()
            break
        except FileExistsError:
            if attempt == 2:
                raise
            time.sleep(1 - now.microsecond / 1_000_000)
    # A re-open copies its private settings and recording history after this folder is created.
    kept = lambda path: path.name == source or any((path / name).exists() for name in ("keep", "headset.jsonl"))
    for old in sorted(path for path in folder.iterdir() if path.is_dir() and not kept(path))[:-10]:
        simulator.remove(old)
    return run


@contextlib.contextmanager
def exclusive(path, timeout=600):
    """One writer per resource, including across processes. Windows releases the lock even after a crash."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a+b") as file:
        file.seek(0)
        start = time.monotonic()
        waiting = False
        while True:
            try:
                msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
                break
            except PermissionError:
                elapsed = time.monotonic() - start
                if elapsed >= timeout:
                    raise Failed(f"timed out waiting for {path}")
                if not waiting and elapsed >= 0.5:
                    print(f"[wait] {path}", file=sys.stderr, flush=True)  # stdout may be one JSON answer
                    waiting = True
                time.sleep(0.1)
        yield  # closing the file releases the byte lock
