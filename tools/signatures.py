"""Checks every signature against the executable, and against the hook map.

The start-up table is src/decima/signatures.h, read as text. For a known build of DS2.exe each signature in the table or
the hook map must match exactly once in `.text`, at the RVA the map gives. What the code uses must be in the map with the
same bytes, and may not be only a `lead`. That holds for every signature written anywhere in src, not only for the table:
the running mod scans for the bytes in the code, so a shorter pattern there than in the map can fail in the game while the
map's own bytes still match once. Without a game the executable part is skipped in plain sight; the code and the map are
still compared, because that needs no game. The executable is only ever read.

Patterns follow src/decima/scan.h: two hex digits or ?? for any byte, one space between them, and an exact byte at both
ends.
"""
import re
import struct
import time
from pathlib import Path

TABLE = "src/decima/signatures.h"
CODE = "src"
USABLE = ("in file", "verified")  # the statuses a signature may have when code depends on it
MAP_HEADER = ["Item", "RVA", "Signature", "Status", "Found"]
HEADER_BYTES = 64 * 1024  # more than any PE's headers
MAX_TEXT = 1 << 30


class Mismatch(Exception):
    """The table, the hook map and the executable do not agree; the message says where."""


def parse_pattern(text):
    """A list with one number per exact byte and None per wildcard. Raises ValueError for anything scan.h refuses."""
    pattern = []
    for token in text.split(" "):
        if token == "??":
            pattern.append(None)
        elif re.fullmatch(r"[0-9A-Fa-f]{2}", token):
            pattern.append(int(token, 16))
        else:
            raise ValueError(f"'{token}' is not two hex digits or ??")
    if pattern[0] is None or pattern[-1] is None:
        raise ValueError("it must start and end with an exact byte")
    return pattern


def spell(pattern):
    return " ".join("??" if byte is None else f"{byte:02X}" for byte in pattern)


# --- the table in the code and the rows of the hook map --------------------------------------------------------------

ROW = re.compile(r'\{\s*"([^"\\]*)"\s*,\s*"([^"\\]*)"\s*\}')


def read_table(path):
    """[(name, pattern)] from the kSignatures list. Anything but plain {"name", "pattern"} rows is refused."""
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", Path(path).read_text(encoding="utf-8"), flags=re.S)
    block = re.search(r"kSignatures\[\]\s*=\s*\{(.*?)\}\s*;", text, re.S)
    if not block:
        raise Mismatch(f"{path}: there is no kSignatures list")
    body = block[1]
    left = ROW.sub("", body).replace(",", "").strip()
    if left:
        raise Mismatch(f'{path}: cannot read "{left[:40]}"; keep the list to plain {{"name", "pattern"}} rows')
    table, errors = [], []
    for name, text in ROW.findall(body):
        try:
            if not name or name in dict(table):
                raise ValueError("the name is empty or used twice")
            table.append((name, parse_pattern(text)))
        except ValueError as why:
            errors.append(f"{name or '(no name)'}: {why}")
    if errors or not table:
        raise Mismatch(f"{path}:\n" + "\n".join(f"  {error}" for error in errors or ["the list is empty"]))
    return table


TEXT = r'"(?:[^"\\]|\\.)*"'
WRITTEN = re.compile(rf"\{{\s*({TEXT}(?:\s*{TEXT})*)\s*,\s*({TEXT}(?:\s*{TEXT})*)\s*\}}")  # C++ joins the literals
BYTES = re.compile(r"(?:[0-9A-Fa-f]{2}|\?\?)(?: (?:[0-9A-Fa-f]{2}|\?\?)){3,}")  # tells a pattern from other text


def join(literals):
    return "".join(literal[1:-1] for literal in re.findall(TEXT, literals))


def read_code(root):
    """[(file, name, pattern)] for each signature written in src outside the start-up table, whatever it is declared as."""
    written, errors = [], []
    for path in sorted((root / CODE).rglob("*")):
        file = path.relative_to(root).as_posix()
        if path.suffix not in (".h", ".cpp") or file == TABLE:
            continue
        text = re.sub(r"//[^\n]*|/\*.*?\*/", "", path.read_text(encoding="utf-8"), flags=re.S)
        for name, pattern in WRITTEN.findall(text):
            if BYTES.fullmatch(join(pattern)):
                try:
                    written.append((file, join(name), parse_pattern(join(pattern))))
                except ValueError as why:
                    errors.append(f"{file}: {join(name)}: {why}")
        rest = WRITTEN.sub(lambda row: "" if BYTES.fullmatch(join(row[2])) else row[0], text)
        errors += [f'{file}: cannot read the signature "{literal[1:30]}..."; write it as {{"name", "pattern"}}'
                   for literal in re.findall(TEXT, rest) if BYTES.fullmatch(literal[1:-1])]
    if errors:
        raise Mismatch("signatures:\n" + "\n".join(f"  {error}" for error in errors))
    return written


def read_map(path):
    """The rows of the `## Signatures` table of a hook map: dicts of name, rva (or None), pattern text and status."""
    lines = Path(path).read_text(encoding="utf-8").splitlines()
    if "## Signatures" not in lines:
        raise Mismatch(f"{path}: there is no '## Signatures' table")
    table = []
    for line in lines[lines.index("## Signatures") + 1:]:
        if line.startswith("|"):
            table.append([cell.strip() for cell in line.strip().strip("|").split("|")])
        elif table:
            break
    if not table or table[0][:5] != MAP_HEADER:
        raise Mismatch(f"{path}: the Signatures table must have the columns {' | '.join(MAP_HEADER)}")
    rows = []
    for cells in table[2:]:  # the header and the line of dashes come first
        if len(cells) < 5:
            raise Mismatch(f"{path}: a row of the Signatures table has {len(cells)} cells, not 5")
        try:
            rva = int(cells[1].strip("`"), 16)
        except ValueError:
            rva = None
        rows.append({"name": cells[0].replace("`", ""), "rva": rva, "pattern": cells[2].strip("`"), "status": cells[3]})
    return rows


def disagreements(table, rows, map_name):
    """What differs between the code and one hook map, apart from where the bytes are in the executable."""
    errors, by_name = [], {}
    for row in rows:
        if row["name"] in by_name:
            errors.append(f"{row['name']}: two rows in {map_name}")
        by_name[row["name"]] = row
    for name, pattern in table:
        row = by_name.get(name)
        if row is None:
            errors.append(f"{name}: in {TABLE} but not in {map_name}")
        elif row["status"] not in USABLE:
            errors.append(f"{name}: the code uses it, but {map_name} says '{row['status']}'; "
                          f"only {' or '.join(repr(word) for word in USABLE)} may be used")
        else:
            try:
                theirs = parse_pattern(row["pattern"])
            except ValueError as why:
                errors.append(f"{name}: the signature in {map_name} is not valid: {why}")
                continue
            if theirs != pattern:
                errors.append(f"{name}: different signatures\n      {map_name}: {spell(theirs)}\n"
                              f"      {TABLE}: {spell(pattern)}")
    return errors


def unmapped(written, rows, map_name):
    """Signatures in the code whose exact bytes are in no usable row. The names may differ, the bytes may not."""
    errors, known = [], {}
    for row in rows:
        try:
            known.setdefault(tuple(parse_pattern(row["pattern"])), row)
        except ValueError:
            pass  # a lead may be only a note, and only_in_map() reports the others
    for file, name, pattern in written:
        row = known.get(tuple(pattern))
        if row is None:
            errors.append(f"{file}: {name}: no row of {map_name} has these bytes\n      {spell(pattern)}")
        elif row["status"] not in USABLE:
            errors.append(f"{file}: {name}: the code uses it, but {map_name} says '{row['status']}'")
    return errors


def only_in_map(table, rows, map_name):
    """The map's claims that the code does not use yet. They are checked in the executable all the same."""
    in_code, extra, errors = {name for name, _ in table}, [], []
    for row in rows:
        if row["status"] in USABLE and row["name"] not in in_code:
            try:
                extra.append((row["name"], parse_pattern(row["pattern"])))
            except ValueError as why:
                errors.append(f"{row['name']}: the signature in {map_name} is not valid: {why}")
    return extra, errors


# --- the executable --------------------------------------------------------------------------------------------------

def text_header(head):
    """(rva, size in memory, bytes in the file, where they start) of `.text`, from the first bytes of a 64-bit PE."""
    def at(kind, offset):
        if offset + struct.calcsize(kind) > len(head):
            raise ValueError("the headers are cut short or point outside themselves")
        return struct.unpack_from("<" + kind, head, offset)[0]

    if at("H", 0) != 0x5A4D:
        raise ValueError("it does not start with MZ")
    nt = at("I", 0x3C)
    if at("I", nt) != 0x4550:
        raise ValueError("it has no PE signature")
    if at("H", nt + 4) != 0x8664 or at("H", nt + 24) != 0x20B:
        raise ValueError("it is not a 64-bit program")
    table = nt + 24 + at("H", nt + 20)
    for index in range(at("H", nt + 6)):
        entry = table + 40 * index
        if at("8s", entry).rstrip(b"\0") == b".text":
            virtual_size, rva, raw_size, pointer = (at("I", entry + step) for step in (8, 12, 16, 20))
            return rva, virtual_size or raw_size, raw_size, pointer  # an old linker's 0 means the size in the file
    raise ValueError("it has no .text section")


def read_text(path):
    """(rva, bytes) of `.text` as the loader maps it. Reads the headers and that section, nothing else."""
    with open(path, "rb") as file:
        try:
            rva, size, raw_size, pointer = text_header(file.read(HEADER_BYTES))
        except ValueError as why:
            raise Mismatch(f"{path}: {why}")
        if not 0 < size <= MAX_TEXT:
            raise Mismatch(f"{path}: .text claims {size:,} bytes")
        file.seek(pointer)
        text = file.read(min(size, raw_size))
    if len(text) < min(size, raw_size):
        raise Mismatch(f"{path}: the file ends inside .text")
    if len(text) < size:  # the loader fills the rest of the section with zeros
        text += bytes(size - len(text))
    return rva, text


def find_all(text, pattern):
    """Every offset where the pattern matches, overlapping matches included.

    The longest run of exact bytes is searched for with bytes.find, and each place it is found is checked as a whole."""
    runs, start = [], 0
    for index, byte in enumerate(pattern + [None]):
        if byte is None:
            if index > start:
                runs.append((start, index - start))
            start = index + 1
    first, length = max(runs, key=lambda run: run[1])
    literal = bytes(pattern[first:first + length])
    whole = re.compile(b"".join(b"." if byte is None else re.escape(bytes([byte])) for byte in pattern), re.S)
    offsets, at = [], text.find(literal)
    while at != -1:
        if at >= first and whole.match(text, at - first):
            offsets.append(at - first)
        at = text.find(literal, at + 1)
    return offsets


def match_errors(table, rows, rva, text):
    """What is wrong with the signatures in `.text`, which starts at `rva`: none, several, or not where the map says."""
    errors, by_name = [], {row["name"]: row for row in rows}
    for name, pattern in table:
        offsets = find_all(text, pattern)
        if not offsets:
            errors.append(f"{name}: no match in .text")
        elif len(offsets) > 1:
            places = ", ".join(f"0x{rva + at:X}" for at in offsets[:3]) + (", ..." if len(offsets) > 3 else "")
            errors.append(f"{name}: {len(offsets)} matches in .text, at RVA {places}")
        elif name in by_name and by_name[name]["rva"] != rva + offsets[0]:
            said = by_name[name]["rva"]
            errors.append(f"{name}: found at RVA 0x{rva + offsets[0]:X}, the hook map says "
                          f"{'no RVA' if said is None else f'0x{said:X}'}")
    return errors


def find_executable(record, settings, identify):
    """(path, version, "") of a known DS2.exe, else (None, None, why). The copy in the lab comes first. Only read."""
    exe = record["game"]["exe"]
    candidates = []
    if "lab_dir" in settings:
        candidates += [Path(settings["lab_dir"]) / "binaries" / build["version"] / exe for build in record["build"]]
    if "game_dir" in settings:
        candidates.append(Path(settings["game_dir"]) / exe)
    present = [path for path in candidates if path.is_file()]
    for path in present:
        version = identify(path, record)
        if version:
            return path, version, ""
    if present:
        return None, None, f"{present[0]} is not a build listed in game.toml"
    return None, None, "no DS2.exe found (set game_dir in local.toml)"


def check(root, record, settings, identify):
    """The line `vrdev check` prints. Raises Mismatch when the code, the hook map or the executable disagree."""
    started, root = time.monotonic(), Path(root)
    errors = []
    try:
        table, written = read_table(root / TABLE), read_code(root)
        exe, version, why_not = find_executable(record, settings, identify)
        known = [build for build in record["build"] if exe is None or build["version"] == version]
        for build in known:
            rows = read_map(root / build["hook_map"])
            errors += disagreements(table, rows, build["hook_map"]) + unmapped(written, rows, build["hook_map"])
            extra, invalid = only_in_map(table, rows, build["hook_map"])
            errors += invalid
        if exe is not None:
            errors += match_errors(table + extra, rows, *read_text(exe))
    except OSError as problem:
        raise Mismatch(f"cannot read {problem.filename}: {problem.strerror}")
    if errors:
        raise Mismatch("signatures:\n" + "\n".join(f"  {error}" for error in errors))
    if exe is None:
        return f"[  --] signatures: skipped, {why_not}; the code and the hook map still agree"
    used = f", {len(table) + len(written)} of them used by the mod" if extra else ""
    return (f"[  ok] signatures: {len(table) + len(extra)} match once in {version}{used} "
            f"({time.monotonic() - started:.1f}s)")
