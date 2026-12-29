"""Project limits that a compiler cannot enforce. Each one answers a problem the previous mod had at scale."""
import re
import subprocess
from pathlib import Path, PurePosixPath

# A layer may include itself and the layers before it (docs/ARCHITECTURE.md).
LAYERS = ("core", "xr", "render", "decima", "ds2", "loader")

MAX_CODE_LINES = 800
MAX_FILE_BYTES = 1024 * 1024
MAX_AGENTS_BYTES = 4096

NATIVE = {".h", ".hpp", ".inl", ".c", ".cpp", ".hlsl"}
CODE = NATIVE | {".py", ".ps1", ".cmake"}
NOT_SOURCE = {".exe", ".dll", ".lib", ".pdb", ".dmp", ".zip", ".core", ".stream", ".dat", ".gpr", ".gzf", ".idb", ".i64"}

INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')
BYTE = r"(?:0x)?(?:[0-9A-Fa-f]{2}|\?\??)"
SIGNATURE = re.compile(rf"(?<![\w?]){BYTE}(?:[ ,]+{BYTE}){{7,}}(?![\w?])|(?:\\x[0-9A-Fa-f]{{2}}){{6,}}")
IMAGE_ADDRESS = re.compile(r"\b0x14[0-9A-Fa-f]{7}\b")  # DS2.exe loads at 0x140000000


def project_files(root):
    """Files Git tracks or would add, as posix paths."""
    out = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                         cwd=root, capture_output=True, check=True).stdout.decode("utf-8")
    return sorted({name for name in out.split("\0") if name and (Path(root) / name).is_file()})


def layer_of(path):
    """'core' for src/core/pose.h, None for anything that is not in a folder of src/."""
    parts = PurePosixPath(path).parts
    return parts[1] if len(parts) > 2 and parts[0] == "src" else None


def include_errors(root, name, lines):
    layer = layer_of(name)
    if layer is None:
        return []
    if layer not in LAYERS:
        return [f"{name}: src/{layer} is not a layer ({', '.join(LAYERS)})"]
    errors = []
    src = (Path(root) / "src").resolve()
    for number, line in enumerate(lines, 1):
        match = INCLUDE.match(line)
        if not match:
            continue
        quoted, header = match[1] == '"', match[2]
        beside = (Path(root) / name).parent / header
        resolved = (beside if quoted and beside.is_file() else src / header).resolve()
        target = resolved.relative_to(src).parts[0] if resolved.is_relative_to(src) else None
        if target in LAYERS and LAYERS.index(target) > LAYERS.index(layer):
            errors.append(f"{name}:{number}: {layer} must not include {target} ({header})")
        elif layer == "core" and target != "core" and (quoted or "." in header or "/" in header):
            errors.append(f"{name}:{number}: core may include only itself and the C++ standard library ({header})")
    return errors


def file_errors(root, name):
    path = Path(root) / name
    suffix = path.suffix.lower()
    data = path.read_bytes()
    errors = []
    if suffix in NOT_SOURCE or data[:2] == b"MZ":
        return [f"{name}: binaries and game files do not belong in the repository"]
    if len(data) > MAX_FILE_BYTES:
        errors.append(f"{name}: {len(data):,} bytes, the limit is {MAX_FILE_BYTES:,}")
    if name == "AGENTS.md" and len(data) > MAX_AGENTS_BYTES:
        errors.append(f"{name}: {len(data):,} bytes, the limit is {MAX_AGENTS_BYTES:,}")
    if suffix not in CODE:
        return errors
    lines = data.decode("utf-8", "replace").splitlines()
    if len(lines) > MAX_CODE_LINES:
        errors.append(f"{name}: {len(lines)} lines, the limit is {MAX_CODE_LINES}")
    if suffix in NATIVE:
        errors += include_errors(root, name, lines)
        if not name.startswith("src/decima/"):
            errors += [f"{name}:{number}: signatures and game addresses belong in src/decima"
                       for number, line in enumerate(lines, 1)
                       if SIGNATURE.search(line) or IMAGE_ADDRESS.search(line)]
    return errors


def check(root, names=None):
    names = project_files(root) if names is None else names
    return [error for name in names for error in file_errors(root, name)]
