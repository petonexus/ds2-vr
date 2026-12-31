"""A private Windows profile for one child. All saves and Steam metadata outside the lab stay read-only."""
import contextlib
import ctypes
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import winreg
from pathlib import Path

import machine
import saves


def compare_cache(source, cache):
    """Check the local index from a completed Steam sync. Never use paths from the index to open files."""
    text = cache.read_text(encoding="utf-8")
    rows = re.findall(r'"([^"\r\n]+)"\s*\{([^{}]*)\}', text)
    fields = {key.replace("\\", "/").casefold(): dict(re.findall(r'"(\w+)"\s*"([^"]*)"', body))
              for key, body in rows}
    files, _ = saves.scan(source)
    # The backup and the watcher always cover the full folder. Skip local files only when Steam
    # has no entry for them. An unexpected download or a newly indexed file still needs checking.
    paths = {}
    for rel in files:
        key = (source.name + "/" + rel).casefold()
        local = (Path(rel).name.casefold() == "steam_autocloud.vdf" or rel == source.name + ".log" or
                 re.fullmatch(r"[0-9]{17}/download/upprm--1-1", rel.casefold()))
        if key in fields or not local:
            paths[key] = source / rel
    if not rows or len(fields) != len(rows) or fields.keys() != paths.keys():
        raise machine.Failed("Steam's local index does not match the set of saves; check sync before opening")
    for key, path in paths.items():
        row = fields[key]
        info = path.stat()
        with path.open("rb") as file:
            digest = hashlib.file_digest(file, "sha1").hexdigest()  # Steam's comparison format
        expected = {"sha": digest, "size": str(info.st_size), "localtime": str(info.st_mtime_ns // 10**9),
                    "syncstate": "1", "persiststate": "0"}
        if any(row.get(k) != v for k, v in expected.items()):
            raise machine.Failed("Steam cache differs from disk or sync state is unknown; leave the saves alone")
    if cache.read_text(encoding="utf-8") != text:
        raise machine.Failed("Steam updated its index during the comparison")
    return len(paths)


def steam(source, app):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            folder = Path(winreg.QueryValueEx(key, "SteamPath")[0])
    except FileNotFoundError:
        raise machine.Failed("cannot locate the local Steam client") from None
    caches = list((folder / "userdata").glob(f"*/{int(app)}/remotecache.vdf"))
    if len(caches) != 1:
        raise machine.Failed("cannot identify one Steam index for this game; check account and cloud state")
    return compare_cache(source, caches[0])


def seed_shaders(source, local):
    """Copy a verified lab snapshot for this executable and say how many files. It only saves time, so whatever is wrong
    with it, the session opens without."""
    made = []
    try:
        return copy_shaders(source, local, made)
    except Exception as problem:
        for path in made:  # half a cache is worse than none
            with contextlib.suppress(OSError):
                path.unlink()
        print(f"shaders: {problem}; the game compiles its shaders again", flush=True)
        return 0


def copy_shaders(source, local, made):
    """Never share writable files with another run. `made` tells what this call has written."""
    if not source.exists():
        return 0
    files, _ = saves.scan(source)
    if not files.pop("manifest.json", None):
        raise machine.Failed("missing shader cache manifest")
    expected = json.loads((source / "manifest.json").read_text(encoding="utf-8"))
    if not files or not isinstance(expected, dict) or files.keys() != expected.keys():
        raise machine.Failed("shader cache file set differs from its manifest")
    for name in files:
        if not re.fullmatch(r"D3DSCache/[0-9a-f]+/[\w&-]+\.dxcache(?:-wal|-shm)?|NVIDIA/DXCache/[0-9a-f]+\.nvph",
                            name, re.IGNORECASE | re.ASCII):
            raise machine.Failed("unexpected file in the lab shader cache")
        if saves.digest(source / name) != expected[name]:
            raise machine.Failed("shader cache checksum mismatch")
    saves.scan(local)  # refuse any links in the fresh private destination
    for name in files:
        target = local / name
        target.parent.mkdir(parents=True, exist_ok=True)
        with (source / name).open("rb") as src, target.open("xb") as dst:
            made.append(target)
            shutil.copyfileobj(src, dst)
        if saves.digest(target) != expected[name]:
            raise machine.Failed("shader cache copy changed")
    return len(files)


def changes(manifest, folder):
    return sum(len(entries) for entries in saves.plan(manifest, folder).values())


def watch(source, manifest):
    expected = {row["path"]: (row["size"], row["mtime_ns"]) for row in manifest["files"]}

    def check():
        files, dirs = saves.scan(source)
        if dirs != set(manifest["dirs"]) or {k: (v.st_size, v.st_mtime_ns) for k, v in files.items()} != expected:
            raise machine.Failed("the real save folder changed during a test; stop and inspect the backup")
    return check


def windows_paths():
    """Run in the child environment. Check both shell APIs the game imports."""
    import uuid
    shell = ctypes.windll.shell32
    paths = []
    for csidl, known in ((5, "FDD39AD0-238F-46AF-ADB4-6C85480369C7"),
                         (26, "3EB685DB-65F9-4CF6-A03A-E3EF65729F3D"),
                         (28, "F1B32785-6FBA-4FCF-9D55-7B8E7F157091")):
        old = ctypes.create_unicode_buffer(260)
        new = ctypes.c_wchar_p()
        if (shell.SHGetFolderPathW(None, csidl, None, 0, old) or
                shell.SHGetKnownFolderPath(uuid.UUID(known).bytes_le, 0, None, ctypes.byref(new))):
            raise machine.Failed("Windows could not resolve a profile folder")
        paths.extend([old.value, new.value])
        ctypes.windll.ole32.CoTaskMemFree(new)
    return paths


def start_offline(folder):
    """In the private copy, choose the game's own option to start offline. A test session has no network, and with the
    option off the game tries to log in, then stops the player with a notice half a minute later. True when it was set."""
    found = False
    for path in folder.glob("*/game_settings.cfg"):
        data = path.read_bytes()
        chosen, count = re.subn(rb'^("AutoLogin"\s+)"[^"\r\n]*"', rb'\1"0"', data, flags=re.MULTILINE)
        found |= count > 0
        if chosen != data:
            path.write_bytes(chosen)
    return found


def verify_offline(folder):
    """Read back the game's own AutoLogin choice in each account of the prepared private copy."""
    configs = list(folder.glob("*/game_settings.cfg"))
    if not configs:
        raise machine.Failed("the private profile has no game settings to verify")
    for path in configs:
        if not path.resolve().is_relative_to(folder.resolve()):
            raise machine.Failed("the game settings are outside the private profile")
        choices = [line.strip() for line in path.read_bytes().splitlines() if line.strip().lower().startswith(b'"autologin"')]
        if len(choices) != 1 or not re.fullmatch(rb'"AutoLogin"[ \t]+"0"', choices[0]):
            raise machine.Failed("the private profile does not confirm an offline start")


def prepare(run, store, backup, base):
    _, manifest = saves.intact(store, backup)
    source = Path(manifest["source"])
    home = run / "profile"
    if saves.overlaps(home, source) or saves.overlaps(home, store):
        raise machine.Failed("the private profile overlaps the real saves or backup")
    home.mkdir()
    documents, roaming, local = home / "Documents", home / "AppData/Roaming", home / "AppData/Local"
    temp = local / "Temp"
    for path in (documents, roaming, temp):
        path.mkdir(parents=True)
    env = {**base, "USERPROFILE": str(home), "HOMEDRIVE": home.drive, "HOMEPATH": str(home)[len(home.drive):],
           "APPDATA": str(roaming), "LOCALAPPDATA": str(local), "TEMP": str(temp), "TMP": str(temp), "HOME": str(home)}
    probe = subprocess.run([sys.executable, "-B", Path(__file__).resolve()], env=env, capture_output=True,
                           timeout=15, text=True, encoding="utf-8", errors="replace")
    expected = [p.resolve() for p in (documents, roaming, local) for _ in range(2)]
    if probe.returncode or [Path(p).resolve() for p in json.loads(probe.stdout)] != expected:
        raise machine.Failed("Windows folders did not resolve inside the private profile; no installation")
    saves.restore(backup, documents / source.name, store, lambda: [])
    if not start_offline(documents / source.name):
        print("the game's option to start offline was not found; expect its notice", flush=True)
    return env


if __name__ == "__main__":
    print(json.dumps(windows_paths()))
