"""Backups of the save folder, built so that a test run cannot cost the player a save.

Every file is stored once, by content hash, under <store>/objects. A backup is one manifest in <store>/manifests. A restore
verifies its backup, backs up what is in the target, then makes the target equal to the manifest. Nothing is deleted: what
does not belong is moved to <store>/set_aside. The save folder is only read, except by a restore, which needs --to-game
to touch the game's own folder. Never run two actions at once. See docs/SAVES.md.
"""
import argparse
import datetime as dt
import hashlib
import json
import ntpath
import os
import re
import stat
import sys
import tempfile
import uuid
from pathlib import Path, PureWindowsPath

CHUNK = 1 << 20
REPARSE = 0x400  # FILE_ATTRIBUTE_REPARSE_POINT: symbolic links, junctions, cloud placeholders
TEMP = ".saves-tmp"  # a file being restored; a crash leaves it, and the next restore sets it aside
SHA = re.compile(r"[0-9a-f]{64}")
LABELS = {"add": "add", "replace": "replace", "touch": "set time", "aside": "set aside", "mkdir": "new folder"}


class Failed(Exception):
    """The action stopped; the message says why."""


def overlaps(a, b):
    a, b = Path(a).resolve(), Path(b).resolve()
    return a == b or a.is_relative_to(b) or b.is_relative_to(a)


def digest(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def copy_hashed(source, destination):
    """Copy to disk and return the sha256 of the bytes that were read."""
    sha = hashlib.sha256()
    with open(source, "rb") as src, open(destination, "wb") as dst:
        while chunk := src.read(CHUNK):
            sha.update(chunk)
            dst.write(chunk)
        dst.flush()
        os.fsync(dst.fileno())
    return sha.hexdigest()


def write_atomic(path, text):
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "w", encoding="utf-8") as file:
        file.write(text)
        file.flush()
        os.fsync(file.fileno())
    os.replace(tmp, path)


def stamp():
    return dt.datetime.now(dt.timezone.utc)


def scan(root):
    """({relative path: lstat} of the files, {relative path} of the folders) under root. Links and reparse points are refused."""
    files, folders = {}, set()

    def visit(folder, prefix):
        with os.scandir(folder) as entries:
            for entry in sorted(entries, key=lambda item: item.name):
                rel, info = prefix + entry.name, entry.stat(follow_symlinks=False)
                if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & REPARSE:
                    raise Failed(f"{rel} is a link or reparse point; refusing to follow it")
                if stat.S_ISDIR(info.st_mode):
                    folders.add(rel)
                    visit(entry.path, rel + "/")
                elif stat.S_ISREG(info.st_mode):
                    files[rel] = info
                else:
                    raise Failed(f"{rel} is not a regular file")

    if getattr(os.lstat(root), "st_file_attributes", 0) & REPARSE or os.path.islink(root):
        raise Failed(f"{root} is a link or reparse point; refusing to follow it")
    visit(root, "")
    return files, folders


def object_path(store, sha):
    return Path(store) / "objects" / sha[:2] / sha


def names(store):
    return sorted(path.name[:-5] for path in (Path(store) / "manifests").glob("*.json"))


def resolve(store, name):
    found = names(store)
    if name == "latest" and found:
        return found[-1]
    if name not in found:
        raise Failed(f"there is no backup named {name}; `saves list` shows them")
    return name


def sound_path(rel):
    for part in rel.split("/"):
        reserved = ntpath.isreserved(part) if hasattr(ntpath, "isreserved") else PureWindowsPath(part).is_reserved()
        if not part or reserved or part.endswith((".", " ")) or any(c in '\\:*?"<>|' or ord(c) < 32 for c in part):
            return False
    return True


def sound(entry):
    return (sound_path(entry["path"]) and SHA.fullmatch(entry["sha256"]) and
            type(entry["size"]) is int and entry["size"] >= 0 and type(entry["mtime_ns"]) is int)


def check_manifest(manifest):
    """Require a single restorable tree before trusting a plan or moving any files."""
    files, dirs = manifest["files"], manifest["dirs"]
    if type(manifest["format"]) is not int or manifest["format"] != 1:
        raise ValueError("unknown backup format")
    if not isinstance(files, list) or not files or not isinstance(dirs, list):
        raise ValueError("expected a nonempty file list and a directory list")
    if not all(map(sound_path, dirs)) or not all(map(sound, files)):
        raise ValueError("an entry has an invalid name or a malformed field")
    folders, seen, sizes = set(dirs), set(), {}
    for rel in [*dirs, *(entry["path"] for entry in files)]:
        if "/" in rel and rel.rpartition("/")[0] not in folders:
            raise ValueError(f"missing parent: {rel!r}")
        key = os.path.normcase(rel)
        if key in seen:
            raise ValueError(f"duplicate path: {rel!r}")
        seen.add(key)
    for entry in files:
        sha, size = entry["sha256"], entry["size"]
        if sizes.setdefault(sha, size) != size:
            raise ValueError(f"conflicting sizes: {entry['path']!r}")


def load(store, name):
    try:
        manifest = json.loads((Path(store) / "manifests" / f"{name}.json").read_text(encoding="utf-8"))
        check_manifest(manifest)
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        raise Failed(f"backup {name} cannot be read: {error}") from error
    return manifest


def problems(store, manifest):
    """What is missing or damaged among the objects a manifest needs."""
    state, found = {}, []
    for entry in manifest["files"]:
        sha, path = entry["sha256"], object_path(store, entry["sha256"])
        if sha not in state:
            state[sha] = ("missing" if not path.is_file() else "damaged" if path.stat().st_size != entry["size"]
                          or digest(path) != sha else None)
        if state[sha]:
            found.append(f"{entry['path']}: {state[sha]}")
    return found


def flag(store, name):
    return Path(store) / "manifests" / f"{name}.keep"


def refuse_if_running(running):
    busy = running()
    if busy:
        raise Failed(f"{', '.join(busy)} is running; close the game and let Steam finish syncing first")


def file_entry(rel, info, sha):
    return {"path": rel, "size": info.st_size, "sha256": sha, "mtime_ns": info.st_mtime_ns}


def put(path, rel, store):
    """Store one file by its hash unless it is stored already. Returns (manifest entry, whether it was new)."""
    before = os.lstat(path)
    sha = digest(path)
    final = object_path(store, sha)
    new = not (final.is_file() and digest(final) == sha)  # a damaged copy is replaced, not trusted
    if new:
        final.parent.mkdir(parents=True, exist_ok=True)
        tmp = Path(store) / "objects" / f"{uuid.uuid4().hex}.tmp"
        try:
            if copy_hashed(path, tmp) != sha:
                raise Failed(f"{rel} changed while it was being read; run the backup again")
            if digest(tmp) != sha:
                raise Failed(f"the copy of {rel} does not match what was read; the disk may be failing")
            os.replace(tmp, final)
        finally:
            tmp.unlink(missing_ok=True)
    after = os.lstat(path)
    if (after.st_size, after.st_mtime_ns) != (before.st_size, before.st_mtime_ns):
        raise Failed(f"{rel} changed while it was being read; run the backup again")
    return file_entry(rel, before, sha), new


def tree_changed(source, files, folders):
    """Check the whole tree again after hashing, including the files read first."""
    current, current_folders = scan(source)
    return (current_folders != folders or current.keys() != files.keys() or
            any((current[rel].st_size, current[rel].st_mtime_ns) != (info.st_size, info.st_mtime_ns)
                for rel, info in files.items()))


def backup(source, store, running):
    """Returns (name, manifest, new objects, new bytes)."""
    refuse_if_running(running)
    source = Path(source)
    if not source.is_dir():
        raise Failed(f"{source} does not exist")
    if overlaps(source, store):
        raise Failed(f"{source} and the backup store {store} overlap")
    files, folders = scan(source)
    if not files:
        raise Failed(f"{source} holds no files; a backup of nothing is refused")
    results = [put(source / rel, rel, store) for rel in files]
    # Sync can replace an earlier file with different bytes and restore its timestamp.
    entries = [entry for entry, _ in results]
    if (tree_changed(source, files, folders) or
            any(digest(source / e["path"]) != e["sha256"] for e in entries) or tree_changed(source, files, folders)):
        raise Failed("the save folder changed during backup; wait for sync to finish and try again")
    manifests = Path(store) / "manifests"
    manifests.mkdir(parents=True, exist_ok=True)
    when = stamp()
    while (path := manifests / f"{when:%Y%m%dT%H%M%S.%f}Z.json").exists():
        when += dt.timedelta(microseconds=1)
    manifest = {"format": 1, "created": when.isoformat(timespec="seconds"), "source": str(source),
                "dirs": sorted(folders), "files": entries}
    try:
        check_manifest(manifest)
    except ValueError as error:
        raise Failed(f"cannot record a restorable backup: {error}") from error
    write_atomic(path, json.dumps(manifest, indent=1))
    return path.name[:-5], manifest, sum(new for _, new in results), sum(e["size"] for e, new in results if new)


def intact(store, name):
    """The name and manifest of a backup whose every object is there and unharmed; otherwise Failed."""
    name = resolve(store, name)
    manifest = load(store, name)
    found = problems(store, manifest)
    if found:
        raise Failed(f"backup {name} is not intact:\n  " + "\n  ".join(found))
    return name, manifest


def prune(store, keep=10):
    """Delete the older backups and the objects only they used. Returns (backups, objects, bytes) removed."""
    if keep < 1:
        raise Failed("prune keeps at least the newest backup")
    found = names(store)
    kept = set(found[-keep:]) | {name for name in found if flag(store, name).exists()}
    used = {entry["sha256"] for name in kept for entry in load(store, name)["files"]}  # unreadable: stop, delete nothing
    for name in set(found) - kept:  # manifests first: a crash then leaves unused objects, never a manifest without them
        (Path(store) / "manifests" / f"{name}.json").unlink()
    removed = freed = 0
    for path in (Path(store) / "objects").glob("*/*"):
        if path.name not in used:
            freed += path.stat().st_size
            removed += 1
            path.unlink()
    for path in (Path(store) / "objects").glob("*.tmp"):  # what an interrupted backup left
        path.unlink()
    return len(found) - len(kept), removed, freed


def plan(manifest, target):
    """What a restore has to do to make target equal to the manifest. Changes nothing."""
    files, folders = scan(target) if target.is_dir() else ({}, set())
    return changes(manifest, files, folders, lambda rel: digest(target / rel))


def changes(manifest, files, folders, checksum):
    wanted = {entry["path"]: entry for entry in manifest["files"]}
    todo = {kind: [] for kind in LABELS}
    for rel, entry in wanted.items():
        info = files.get(rel)
        if info is None:
            todo["add"].append(rel)
        elif info.st_size != entry["size"] or checksum(rel) != entry["sha256"]:
            todo["replace"].append(rel)
        elif info.st_mtime_ns != entry["mtime_ns"]:
            todo["touch"].append(rel)
    extra = [rel for rel in files if rel not in wanted] + [rel for rel in folders if rel not in manifest["dirs"]]
    inside = set(manifest["dirs"])
    # only the top of an extra folder: what is below travels with it
    todo["aside"] = sorted(rel for rel in extra if "/" not in rel or rel.rpartition("/")[0] in inside)
    todo["mkdir"] = [rel for rel in manifest["dirs"] if rel not in folders]
    return todo


def unchanged(path, before):
    after = path.lstat()
    return (os.path.samestat(before, after) and before.st_size == after.st_size and
            before.st_mtime_ns == after.st_mtime_ns)


def set_aside(target, rel, destination):
    """Move a file or folder out of the target, keeping its path. A copy is checked before the original goes."""
    source = target / rel
    if source.is_dir():
        (destination / rel).mkdir(parents=True, exist_ok=True)
        for child in sorted(os.listdir(source)):
            set_aside(target, f"{rel}/{child}", destination)
        os.rmdir(source)  # empty by now; rmdir refuses anything else
        return
    moved = destination / rel
    moved.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.rename(source, moved)
    except OSError:  # another disk
        part = moved.with_name(moved.name + ".part")
        info = os.lstat(source)
        sha = copy_hashed(source, part)
        if sha != digest(part) or sha != digest(source):
            raise Failed(f"the copy of {rel} in {destination} does not match; the original stays")
        os.utime(part, ns=(info.st_atime_ns, info.st_mtime_ns))
        os.replace(part, moved)
        if not unchanged(source, info):
            raise Failed(f"{rel} changed while moving it aside; the original stays")
        os.unlink(source)


def check_previous(path, previous):
    """The old file must still be the one whose contents are in the safety backup."""
    info = path.lstat()
    if (not stat.S_ISREG(info.st_mode) or getattr(info, "st_file_attributes", 0) & REPARSE or
            info.st_size != previous["size"] or info.st_mtime_ns != previous["mtime_ns"] or
            digest(path) != previous["sha256"] or not unchanged(path, info)):
        raise Failed(f"{previous['path']} changed during restore. Wait for sync to finish and preview again")


def place(entry, target, store, previous):
    """Stage beside the destination. A new file must never replace a late arrival."""
    destination = target / entry["path"]
    with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=TEMP, delete=False) as file:
        tmp = Path(file.name)
    try:
        if copy_hashed(object_path(store, entry["sha256"]), tmp) != entry["sha256"] or digest(tmp) != entry["sha256"]:
            raise Failed(f"the copy of {entry['path']} is damaged; nothing else was changed after it")
        os.utime(tmp, ns=(entry["mtime_ns"], entry["mtime_ns"]))
        if previous is not None:
            check_previous(destination, previous)
            os.replace(tmp, destination)
        elif os.name == "nt":
            os.rename(tmp, destination)  # Windows refuses to overwrite an existing name.
        else:
            os.link(tmp, destination)  # POSIX rename would overwrite. Both files are in the same folder.
    except FileExistsError as error:
        raise Failed(f"{entry['path']} changed during restore. The new file was left in place") from error
    finally:
        tmp.unlink(missing_ok=True)


def restore_target(name, target, store, running):
    """Verify the backup and destination for both a preview and a restore."""
    target = Path(target).absolute()
    refuse_if_running(running)
    name, manifest = intact(store, name)  # before anything is touched
    if overlaps(target, store) or (target.exists() and not target.is_dir()):
        raise Failed(f"{target} cannot be restored to: it is a file or overlaps the backup store")
    return name, manifest, target


def restore(name, target, store, running, before=None):
    """Make target equal to a backup. before(plan) may return False to stop once the plan is known. Returns (plan, name of
    the backup made of the target first). If it fails halfway, run it again."""
    store = Path(store).absolute()
    name, manifest, target = restore_target(name, target, store, running)
    destination = target.resolve()
    # Remember the exact target behind the proposed actions. A second write can still look
    # like the same "replace", and a whole extra folder shares one "set aside" line.
    files, folders = scan(target) if target.is_dir() else ({}, set())
    hashes = {rel: digest(target / rel) for rel in files}
    todo = changes(manifest, files, folders, hashes.__getitem__)
    if before is not None and before({kind: paths.copy() for kind, paths in todo.items()}) is False:
        return todo, None
    expected = {"dirs": sorted(folders), "files": [file_entry(rel, info, hashes[rel]) for rel, info in files.items()]}
    safety, saved = None, expected
    if files:
        safety, _, _, _ = backup(target, store, running)
        _, saved = intact(store, safety)
    # Recheck even an initially empty destination. The backup and verification can take
    # time, so check the process again just before making the first change to the target.
    refuse_if_running(running)
    if (target.resolve() != destination or saved["dirs"] != expected["dirs"] or saved["files"] != expected["files"] or
            any(plan(saved, target).values())):
        raise Failed(f"the restore target changed after the plan. Wait for sync to finish and preview {name} again")
    if files:
        refuse_if_running(running)
    if target.resolve() != destination or ((files or folders or target.is_dir()) and tree_changed(target, files, folders)):
        raise Failed(f"the restore target changed during verification. Wait for sync to finish and preview {name} again")
    if not any(todo.values()) and target.is_dir():
        return todo, safety
    aside = Path(store) / "set_aside" / f"{stamp():%Y%m%dT%H%M%S.%f}Z"
    for rel in todo["aside"]:
        set_aside(target, rel, aside)
    target.mkdir(parents=True, exist_ok=True)
    for rel in manifest["dirs"]:
        (target / rel).mkdir(parents=True, exist_ok=True)
    entries = {entry["path"]: entry for entry in manifest["files"]}
    previous = {entry["path"]: entry for entry in expected["files"]}
    for rel in todo["add"] + todo["replace"]:
        place(entries[rel], target, store, previous.get(rel))
    for rel in todo["touch"]:
        check_previous(target / rel, previous[rel])
        os.utime(target / rel, ns=(entries[rel]["mtime_ns"],) * 2)
    left = plan(manifest, target)
    if any(left.values()):
        raise Failed(f"the folder still differs from backup {name}: {left}")
    return todo, safety


def mb(count):
    return f"{count / 1024**2:,.1f} MB"


def show(todo):
    print(", ".join(f"{len(todo[kind])} {label}" for kind, label in LABELS.items()) or "nothing to change")
    for kind, label in LABELS.items():
        for rel in todo[kind]:
            print(f"  {label:<10} {rel}")


def parser():
    top = argparse.ArgumentParser(prog="vrdev.py saves", description=__doc__.split("\n\n")[0])
    action = top.add_subparsers(dest="action", required=True)
    action.add_parser("backup", help="store the save folder")
    action.add_parser("list", help="show the backups")
    action.add_parser("verify", help="re-hash every object of a backup").add_argument("name", nargs="?", default="latest")
    one = action.add_parser("restore", help="make a folder equal to a backup")
    one.add_argument("name")
    one.add_argument("target", help="the folder to change; the game's own folder also needs --to-game")
    one.add_argument("--to-game", action="store_true", help="allow the target to be the game's save folder")
    one.add_argument("--dry-run", action="store_true", help="print what would change and stop")
    action.add_parser("prune", help="delete old backups").add_argument("--keep", type=int, default=10, metavar="N")
    action.add_parser("keep", help="mark a backup so prune never deletes it").add_argument("name")
    return top


def cli(argv, save_dir, store, running):
    real, args = Path(save_dir).expanduser(), parser().parse_args(argv)
    for stream in (sys.stdout, sys.stderr):  # a file name must never crash the report of what was done to it
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="backslashreplace")
    try:
        if args.action == "backup":
            name, manifest, new, size = backup(real, store, running)
            total = sum(entry["size"] for entry in manifest["files"])
            print(f"[  ok] backup {name}: {len(manifest['files'])} files, {mb(total)}; {new} new objects, {mb(size)} stored")
        elif args.action == "list":
            for name in names(store):
                try:
                    files = load(store, name)["files"]
                    line = f"{len(files):>4} files  {mb(sum(e['size'] for e in files)):>10}"
                except Failed:
                    line = "unreadable"
                print(f"{name}  {line}{'  keep' if flag(store, name).exists() else ''}")
        elif args.action == "verify":
            name, manifest = intact(store, args.name)
            print(f"[  ok] backup {name} is intact: {len(manifest['files'])} files")
        elif args.action == "restore":
            if Path(args.target).resolve() == real.resolve():
                if not args.to_game:
                    raise Failed("restoring the game's save folder requires --to-game")
            elif args.to_game or overlaps(args.target, real):
                raise Failed("choose a separate folder or use --to-game with the exact save folder, never a parent or subfolder")

            if args.dry_run:
                _, manifest, target = restore_target(args.name, args.target, store, running)
                show(plan(manifest, target))
                print("[  ok] dry run: nothing was changed")
            else:
                _, safety = restore(args.name, args.target, store, running, show)
                print(f"[  ok] restored; what was there is backed up as {safety}" if safety else "[  ok] restored into an empty folder")
        elif args.action == "prune":
            backups, objects, size = prune(store, args.keep)
            print(f"[  ok] deleted {backups} backups and {objects} unused objects ({mb(size)})")
        else:
            flag(store, resolve(store, args.name)).touch()
    except (Failed, OSError) as error:
        print(f"[FAIL] {error}", file=sys.stderr)
        return 1
    return 0
