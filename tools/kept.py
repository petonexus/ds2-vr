"""Greens that still count. A result is kept with a key over everything it depends on, and counts while that key is the same.
Only a pass is kept. A test whose dependencies cannot all be named has no key, and always runs."""
import datetime as dt
import functools
import hashlib
import json
import os
import re
import struct
import sys
import threading
import winreg
from pathlib import Path

import limits
import machine
import saves
import simulator

FORMAT = 1  # of the keys and of the file: another number forgets every kept green
WATCHED = ("DS2VR_", "XR", "ASAN_", "PYTHON", "GITHUB_ACTIONS")  # the variables that the mod and its tests read


def seal(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode("utf-8")).hexdigest()


# --- files -----------------------------------------------------------------------------------------------------------

def digest(path):
    """The content of a file, or None without one. Read again only when its size or its time changed."""
    try:
        info = os.stat(path)
        return _digest(str(path), info.st_size, info.st_mtime_ns)
    except OSError:
        return None


@functools.lru_cache(maxsize=None)
def _digest(path, size, changed):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class Tree:
    """The files of the project, those Git tracks or would add, with their content at one moment, and the folders of DLLs
    that were looked at with them."""
    def __init__(self, root):
        self.root, self.folders = Path(root), {}

    @functools.cached_property
    def files(self):
        return {name: digest(self.root / name) for name in limits.project_files(self.root)}

    @functools.cached_property
    def names(self):
        return seal(sorted(self.files))

    @functools.cached_property
    def whole(self):
        return seal([self.files, machine.local_settings(self.root)])

    def now(self):
        """Read everything at once: a caller that asks again after a run must not get what the run left."""
        _ = self.whole
        return self

    def beside(self, path):
        """The DLLs in the folder of a program, which it loads by their name alone."""
        if path.parent not in self.folders:
            self.folders[path.parent] = list(modules(path.parent, ".dll"))
        return self.folders[path.parent]


def header(data):
    """Where the header of a linked 64-bit program is, or None for anything else."""
    pe = struct.unpack_from("<I", data, 0x3C)[0] if data[:2] == b"MZ" and len(data) >= 0x40 else len(data)
    return pe if data[pe:pe + 4] == b"PE\0\0" and data[pe + 24:pe + 26] == b"\x0b\x02" else None


def modules(folder, *suffixes):
    """The linked programs in a folder. One case of CTest leaves a broken DLL beside the good ones on purpose."""
    for path in folder.iterdir():
        if path.suffix.lower() in suffixes:
            with open(path, "rb") as file:
                if header(file.read(4096)) is not None:
                    yield path


def unstamped(data):
    """A linked program without what changes on every link of the same code: the time, and the number and place of its
    debug file. Ninja links every program of a layer again when one file of the layer changes."""
    data, pe = bytearray(data), header(data)
    if pe is None:
        return data
    sections, optional = struct.unpack_from("<H12xH", data, pe + 6)
    rva, size = struct.unpack_from("<II", data, pe + 24 + 112 + 6 * 8)  # the debug directory
    places = [(pe + 8, 4)]
    for number in range(sections):
        length, start, raw, offset = struct.unpack_from("<8xIIII", data, pe + 24 + optional + 40 * number)
        if start <= rva < start + max(length, raw):
            for entry in range(rva - start + offset, rva - start + offset + size, 28):
                kind, count, _, where = struct.unpack_from("<12xIIII", data, entry)
                places += [(entry + 4, 4)] + ([(where + 4, count - 4)] if kind == 2 else [])  # 2 is CodeView
    for start, count in places:
        data[start:start + count] = bytes(count)
    return data


def held(data, folder):
    """The paths in `folder` that a program carries: its own source by __FILE__, or one that CMake compiled in."""
    found = set()
    for text in {str(folder), Path(folder).as_posix()}:
        for coding, rest in (("utf-8", rb"[ -~]*"), ("utf-16-le", rb"(?:[ -~]\0)*")):
            needle = text.encode(coding)
            if needle in data:
                found.update(m.decode(coding) for m in re.findall(re.escape(needle) + rest, data))
    return found


@functools.lru_cache(maxsize=None)
def _program(path, size, changed, root, output):
    data = unstamped(Path(path).read_bytes())
    built = held(data, output)
    sources = held(data, root)
    if output.is_relative_to(root):  # ccache gives the compiler, and with it __FILE__, the sources as seen from the build tree
        sources |= held(data, Path(*[".."] * len(output.relative_to(root).parts)))
    return hashlib.sha256(data).hexdigest(), built, {text for text in sources if text not in built}


# --- what a case of CTest depends on ----------------------------------------------------------------------------------

def computer():
    """What a green rests on outside the project: Windows, the display drivers and Python."""
    windows = r"SOFTWARE\Microsoft\Windows NT\CurrentVersion"
    display = r"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"
    rows = [sys.version]
    for path, names in ((windows, ("CurrentBuildNumber", "UBR")),
                        *((rf"{display}\{number:04}", ("DriverDesc", "DriverVersion")) for number in range(8))):
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, path) as key:
                rows.append([str(winreg.QueryValueEx(key, name)[0]) for name in names])
        except OSError:
            continue
    return rows


def watched(env):
    return {name: value for name, value in env.items() if name.startswith(WATCHED)}


def common(env, toolchain, lab):
    """What every case shares. The simulator counts for unit tests too: a full check starts them with its variables."""
    folder = simulator.home(lab)
    return [FORMAT, computer(), toolchain, watched(env),
            [folder.name, digest(simulator.runtime_dll(folder)), digest(simulator.manifest(folder))],
            sorted(map(str, simulator.installed_layers()))]


def inputs(case, output):
    """(the files a case is given, whether it can read the sources), or None when something it is given is not there."""
    command = case["command"]
    whole, found = not Path(command[0]).is_relative_to(output), []  # a script, run by Python or CMake, can read anything
    for path in filter(Path.is_absolute, map(Path, command)):
        if path.is_dir():
            found += modules(path, ".dll", ".exe")
        elif path.is_file():
            found.append(path)
        else:
            return None
    settings = [text for p in case["properties"] if p["name"] == "ENVIRONMENT" for text in p["value"]]
    for path in filter(Path.is_absolute, (Path(text.partition("=")[2]) for text in [*command[1:], *settings])):
        if path.is_file():
            found.append(path)
        elif not path.is_relative_to(output):  # the folder of the sources. One in the build tree is where the case writes
            whole = True
    return found, whole


def case_key(case, shared, output, tree):
    """The seal of one case, or None when not all it depends on can be named. A test program finds a file only by a path that
    it is given or carries, or beside itself."""
    given = inputs(case, output) if case.get("command") else None
    if given is None:
        return None
    waiting, whole = given
    files = {}
    while waiting:
        path = waiting.pop()
        if str(path) in files:
            continue
        waiting += tree.beside(path)
        if not path.is_relative_to(output):
            files[str(path)] = digest(path)
            continue
        info = path.stat()
        files[str(path)], built, sources = _program(str(path), info.st_size, info.st_mtime_ns, tree.root, output)
        whole = whole or bool(sources)
        if not all(Path(text).is_file() for text in built):
            return None
        waiting += map(Path, built)
    return seal([shared, case["command"], case["properties"], files, tree.whole if whole else None])


# --- the file ---------------------------------------------------------------------------------------------------------

def origin(root):
    """Which commit was tested and when. A + says that it had edits on top."""
    import bench_data
    now = bench_data.revision(Path(root))
    return dict(commit=(now["commit"] or "unknown")[:8] + ("+" if now["dirty"] else ""),
                at=dt.datetime.now().isoformat(timespec="seconds"))


class Ledger:
    """The kept greens of one build folder. Whoever changes it holds the lock of what it tests."""
    def __init__(self, path):
        self.path, self.lock = Path(path), threading.Lock()

    def rows(self):
        """{name: {key, commit, at, ...}}. A file that is missing, broken or of another format keeps nothing."""
        try:
            data = json.loads(self.path.read_text(encoding="utf-8"))
            if data["format"] != FORMAT:
                return {}
            return {name: row for name, row in data["kept"].items() if isinstance(row["key"], str)}
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            return {}

    def change(self, gone, new=()):
        """Forget some results and add others, in one step."""
        with self.lock:
            old = self.rows()
            rows = {**{name: row for name, row in old.items() if name not in gone}, **dict(new)}
            if rows != old:
                self.path.parent.mkdir(parents=True, exist_ok=True)
                saves.write_atomic(self.path, json.dumps(dict(format=FORMAT, kept=rows), indent=1))
