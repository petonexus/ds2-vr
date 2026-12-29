"""The zip that a player would get. It is only written to a folder of this PC: publishing it is Marco's decision alone."""
import hashlib
import os
import re
import tempfile
import subprocess
import zipfile
from pathlib import Path

import install
import machine

DEPENDENCIES = "openxr-sdk-1.1.65", "imgui-1.93.1", "safetyhook-0.7.0"
SOURCES = (".cpp", ".h", ".inl", ".hlsl", ".txt", ".cmake", ".toml", ".def")
RELEASE = "R47"
LAUNCHER = "DS2 VR Player.exe"
MANUAL = "Manual/version.dll"
STAMP = (2026, 1, 1, 0, 0, 0)  # the same files give the same zip


def stale(built, root):
    """The first source newer than the DLL, or None: `build` alone does not make the players' DLL."""
    made = Path(built).stat().st_mtime
    places = [path for name in ("src", "cmake") for path in (Path(root) / name).rglob("*")] + [Path(root) / "CMakeLists.txt", Path(root) / "game.toml"]
    return next((path for path in places if path.is_file() and path.suffix in SOURCES and path.stat().st_mtime > made), None)


def stale_launcher(built, root):
    """Page resources and launcher changes can leave the embedded DLL untouched."""
    tools = Path(root) / "tools"
    made = Path(built).stat().st_mtime
    player = (path for path in (tools / "player").glob("*")
              if path.suffix in (".cpp", ".h", ".in", ".html", ".css", ".js", ".py") or path.name == "CMakeLists.txt")
    shared = (tools / "launcher" / name for name in ("page.html", "page.css"))
    return next((path for path in (*player, *shared) if path.is_file() and path.stat().st_mtime > made), None)


def between(path, start, end):
    """The licence that a source file carries, without the marks of its comment."""
    found = re.search(re.escape(start) + r".*?" + re.escape(end), Path(path).read_text(encoding="utf-8"), re.S)
    if not found:
        raise machine.Failed(f"no licence text in {path}")
    return "\n".join(re.sub(r"^ \* ?|^\*+$", "", line).rstrip() for line in found[0].splitlines())


def notices(root, deps):
    """The licence texts that must go with a program that has these libraries inside."""
    openxr, imgui, hook = (Path(deps) / name for name in DEPENDENCIES)
    texts = (("OpenXR SDK, Khronos Group", (openxr / "LICENSE").read_text(encoding="utf-8")),
             ("Dear ImGui, Omar Cornut", (imgui / "LICENSE.txt").read_text(encoding="utf-8")),
             ("SafetyHook 0.7.0, cursey", (root / "docs/licences/safetyhook-bsl.txt").read_text(encoding="utf-8")),
             # Both libraries use the same MIT text in the pinned amalgamation.
             ("Zydis and Zycore-C, zyantific · Florian Bernd, Joel Hoener and Mappa",
              between(hook / "Zydis.c", "Original Author : Florian Bernd", "SOFTWARE.\n\n***")),
             ("FS25VR, nick10180", between(root / "src/render/frame_warp.hlsl", "MIT License", "SOFTWARE.")),
             ("Barlow Condensed, The Barlow Project Authors", (root / "docs/licences/barlow-ofl.txt").read_text(encoding="utf-8")))
    line = "=" * 80
    return "\n\n".join(f"{line}\n{name}\n{line}\n\n{text.strip()}" for name, text in texts) + "\n"


def archive_name(commit):
    return f"DS2-VR-{RELEASE}-{commit}.zip"


def contents(root, deps, built, launcher, version, commit):
    """Name in the zip -> its bytes. Nothing else goes in, so nothing of the game can."""
    dll = Path(built).read_bytes()
    program = Path(launcher).read_bytes()
    if not dll or dll not in program:
        raise machine.Failed("the launcher must contain the exact DLL supplied for manual installation")
    # A debug symbol path is embedded even if the .pdb itself stays outside the ZIP.
    for name, image in ((MANUAL, dll), (LAUNCHER, program)):
        for entry in re.finditer(rb"RSDS.{20}([^\0]+?\.pdb)\0", image, re.DOTALL | re.IGNORECASE):
            if any(part in entry[1] for part in (b"/", b"\\", b":")):
                raise machine.Failed(f"{name} contains a local PDB path. Rebuild with /PDBALTPATH:%_PDB%.")
    words = {"{release}": RELEASE, "{version}": version, "{sha256}": hashlib.sha256(dll).hexdigest(), "{commit}": commit,
             "{launcher_sha256}": hashlib.sha256(program).hexdigest()}
    # Keep the proxy out of the launcher's own DLL search directory.
    files = {MANUAL: dll, LAUNCHER: program, "LICENSE.txt": (root / "LICENSE").read_bytes(), "THIRD_PARTY.md": (root / "THIRD_PARTY.md").read_bytes(),
             "NOTICES.txt": notices(root, deps).encode("utf-8")}
    for name in ("LEIA-ME.txt", "README.txt"):
        text = (root / "docs/player" / name).read_text(encoding="utf-8")
        for word, value in words.items():
            text = text.replace(word, value)
        files[name] = text.replace("\n", "\r\n").encode("utf-8-sig")  # so that any Notepad reads it
    return files


def write(target, files):
    # A partial archive has no .zip extension. Validate names, CRCs and bytes before exposing it.
    target = Path(target)
    with tempfile.NamedTemporaryFile(dir=target.parent, suffix=".partial", delete=False) as item:
        temp = Path(item.name)
    try:
        with zipfile.ZipFile(temp, "w", zipfile.ZIP_DEFLATED) as out:
            for name in sorted(files):
                out.writestr(zipfile.ZipInfo(f"DS2-VR/{name}", STAMP), files[name], zipfile.ZIP_DEFLATED, 9)
        with zipfile.ZipFile(temp) as check:
            if check.namelist() != [f"DS2-VR/{name}" for name in sorted(files)] or any(
                    check.read(f"DS2-VR/{name}") != data for name, data in files.items()):
                raise machine.Failed("package verification failed")
        if target.exists():
            if target.is_file() and temp.read_bytes() == target.read_bytes():
                return
            raise machine.Failed(f"refusing to replace a different file: {target}")
        os.rename(temp, target)
    finally:
        temp.unlink(missing_ok=True)


def make(folder):
    root, settings, record = machine.ROOT, machine.local_settings(), machine.game_record()
    git = lambda *words: subprocess.run(["git", *words], cwd=root, capture_output=True, text=True, check=True).stdout.strip()
    if git("status", "--porcelain"):
        raise machine.Failed("commit first: the package names the commit that it was made from")
    output = machine.build_dir(root, settings)
    built = install.built_files(record, output, "player").get(record["mod"]["loader"])
    launcher = output / "dev" / "launcher" / LAUNCHER
    if not launcher.is_file():
        raise machine.Failed("the launcher is not built")
    if newer := stale_launcher(launcher, root):
        raise machine.Failed(f"{newer} is newer than the players' launcher")
    if not built or (newer := stale(built, root)):
        raise machine.Failed("the players' DLL is not built" if not built else f"{newer} is newer than the players' DLL")
    commit = git("rev-parse", "--short", "HEAD")
    target = Path(folder) / archive_name(commit)
    files = contents(root, machine.lab_dir(root, settings) / "deps", built, launcher, record["build"][-1]["version"], commit)
    write(target, files)
    return target, files
