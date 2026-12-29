"""A Claude Code PreToolUse hook that enforces the hard rules of AGENTS.md. It reads the tool call as JSON on stdin.

Exit code 2 blocks the call and sends stderr to the agent. Rules, each with a message that says what to do instead:
launch-game (starting DS2.exe, a steam:// link or steam -applaunch), game-folder and saves-folder (writing, copying,
moving, deleting or redirecting into them, or Write/Edit on a path in them), destructive-git, agent-credit (a commit,
tag, pull request or release that credits an agent or names another author). Reading, searching and mentioning stay
allowed. A broken guard must not stop work, so an internal error lets the call through with a warning.
"""
import contextlib
import json
import os
import posixpath
import re
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SHELLS, FILE_TOOLS = {"Bash", "PowerShell"}, {"Write", "Edit", "MultiEdit", "NotebookEdit"}
MESSAGES = {
    "launch-game": "Opening the game needs Marco's OK in chat for that run and a free screen (python tools/vrdev.py "
                   "doctor). Prepare the run and ask him; do not start DS2.exe, a steam:// link or steam -applaunch.",
    "game-folder": "The game folder is read-only (reading is fine). The mod goes in and out only through python "
                   "tools/vrdev.py install / remove, which check hashes and can always undo themselves.",
    "saves-folder": "The save folder is never written by hand (reading is fine). Work on a copy in the lab folder.",
    "destructive-git": "This can discard or hide work that other sessions keep here. Undo your own change with an edit "
                       "or a new commit, and ask Marco for anything else. status, diff, log and stash list stay allowed.",
    "agent-credit": "Only Marco appears as author or contributor. Write the text without a Co-authored-by trailer, a "
                    "'Generated with/by' line or a robot emoji, and without --author or -c user.* (git uses the "
                    "configured identity).",
}
REDIRECT = "\0>"
TOKEN = re.compile(r"""(?P<sep>&&|\|\||[;|&\n])|(?P<redirect>[\d*]?>>?(?:&\d*)?)
                       |(?P<word>(?:"[^"]*"?|'[^']*'?|\\[ ]|[^\s;|&>"'])+)""", re.X)
QUOTED = re.compile(r"\"([^\"]*)\"?|'([^']*)'?|\\ ")
HEREDOC = re.compile(r"<<-?\s*(['\"]?)(\w+)\1([^\n]*)\n(?:(.*?)\n)?[ \t]*\2[ \t]*(?=\n|$|\))", re.S)
HERESTRING = re.compile(r"@(['\"])[ \t]*\n(.*?)\n\1@", re.S)
ASSIGN = re.compile(r"(?:^|(?<=[\s;&|(]))\$?(?:env:)?(\w+)\s*=\s*(\"[^\"\n]*\"|'[^'\n]*'|[^\s;&|\"']+)", re.M)
CREDIT = re.compile(r"(?im)(?:^|[\n=]|`n|\\n|-m)[ \t]*(?:co-authored-by[ \t]*:|[^\w\n]*generated[ \t]+(?:with|by)\b)"
                    r"|\U0001F916")
WRITES = re.compile(r"\b(?:remove|unlink|rmtree|rmdir|rename|replace|copy\w*|move|write\w*|mkdir|makedirs|symlink)\b"
                    r"|open\([^)]*['\"][wax+]")
LAUNCHERS = {"start", "start-process", "saps", "explorer", "invoke-item", "ii", "steam", "rundll32", "open", "xdg-open"}
WRAPPERS = {"sudo", "env", "command", "exec", "nohup", "time", "call", "builtin"}
RUN_FLAGS = {"cmd": r"(?i)/[ck]", "powershell": r"(?i)-c|-command", "bash": r"-[a-z]*c"}
RUN_FLAGS.update(pwsh=RUN_FLAGS["powershell"], sh=RUN_FLAGS["bash"], zsh=RUN_FLAGS["bash"], dash=RUN_FLAGS["bash"])
EVAL = {"iex", "invoke-expression", "eval"}
# Verbs that change every path they get, verbs that copy (only the destination changes), and flags naming a folder.
CHANGES = set("mv move move-item mi rm del erase rd rmdir ri remove-item mkdir md touch ln mklink new-item ni set-content "
              "sc add-content ac clear-content clc out-file tee tee-object truncate rename ren rename-item rni chmod "
              "chown attrib icacls takeown set-itemproperty sp".split())
COPIES = set("cp copy copy-item cpi xcopy robocopy rsync install scp".split())
FLAGS = {"tar": ("-c", "--directory"), "unzip": ("-d",), "7z": ("-o",), "expand-archive": ("-destinationpath",),
         "curl": ("-o", "--output"), "wget": ("-o", "-p"), "iwr": ("-outfile",), "invoke-webrequest": ("-outfile",)}


def expand(text, variables):
    def value(match):
        name = match[1] or match[2]
        found = variables.get(name.lower()) or os.environ.get(name)
        return found or (str(Path.home()) if name.lower() in ("home", "userprofile") else match[0])
    return re.sub(r"\$\{?(?:env:)?(\w+)\}?|%(\w+)%", value, text)


def norm(path, cwd, variables=None):
    """An absolute path with forward slashes: Git Bash (/d/x) and WSL (/mnt/d/x) forms, ~, $VAR and %VAR% included."""
    path = expand(path, variables or {}).replace("\\", "/")
    path = re.sub(r"^/(?:mnt/)?([A-Za-z])(?=/|$)", r"\1:", re.sub(r"^//[?.]/", "", path))
    path = Path.home().as_posix() + path[1:] if path.startswith("~") else path
    return posixpath.normpath(path if re.match(r"[A-Za-z]:/|/", path) else f"{cwd}/{path}")


def zone(path, ctx, state):
    """'saves' or 'game' when the path, or what a link in it leads to, is inside that folder (a root starting with /
    matches anywhere), else None."""
    found = norm(path, state["cwd"], state["vars"])
    for name in ("saves", "game"):
        for where in (found.lower(), os.path.realpath(found).replace("\\", "/").lower()):  # a link may lead in
            for root in ctx[name]:
                if where == root or where.startswith(root + "/") or (root.startswith("/") and root + "/" in where + "/"):
                    return name
    return None


def read_toml(path):
    try:
        return tomllib.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def context(root, cwd, identity):
    """Names come from game.toml and local.toml; a worktree reads the local.toml of the main checkout."""
    record, main = read_toml(root / "game.toml")["game"], root
    with contextlib.suppress(OSError):  # a worktree's .git file points into the main checkout
        pointer = re.match(r"gitdir:\s*(.+?)[\\/]\.git[\\/]worktrees[\\/]", (root / ".git").read_text(encoding="utf-8"))
        main = Path(pointer[1]) if pointer else root
    local = read_toml(root / "local.toml") or read_toml(main / "local.toml")
    both = lambda path: [path.lower(), os.path.realpath(path).replace("\\", "/").lower()]  # as written, and where it leads
    saves = norm(record["save_dir"], "")
    game = [f"/steamapps/common/{record['install_folder'].lower()}"]
    game += both(norm(local["game_dir"], "")) if "game_dir" in local else []

    def configured():
        get = lambda key: subprocess.run(["git", "config", "--get", key], cwd=root, capture_output=True, text=True,
                                         timeout=10).stdout.strip()
        return identity or (get("user.name"), get("user.email"))

    return {"settings": local, "cwd": norm(cwd or str(root), ""), "exe": record["exe"].lower(), "app": str(record["steam_app"]),
            "game": game, "saves": [*both(saves), "/" + "/".join(saves.lower().split("/")[-2:])], "identity": configured}


def split(text):
    """Segments (lists of words) of a shell command. ; | & and newlines end a segment, quotes group, a > is the word
    REDIRECT and the next word is its target. Standalone braces of a script block end a segment as well."""
    segments, segment = [], []
    unquote = lambda m: " " if m[1] is None and m[2] is None else m[1] or m[2] or ""
    for match in TOKEN.finditer(text):
        if match["sep"] or match["word"] in ("{", "}"):
            segments.append(segment)
            segment = []
        elif match["redirect"]:
            segment += [] if match["redirect"].endswith(("&", "&1", "&2")) else [REDIRECT]
        elif match["word"]:
            segment.append(QUOTED.sub(unquote, match["word"]))
    return [s for s in segments + [segment] if s]


def base(word):
    """The last part of a path, lower case: the program or file a word names."""
    return word.replace("\\", "/").rstrip("/").split("/")[-1].strip("'\"()").lower()


def positional(args):
    return [a for a in args if not re.match(r"(-[A-Za-z-]|/[A-Za-z?]+(:.*)?$)", a)]


def flag_values(args, names):
    """Values of flags written `-o dir`, `-o=dir`, `-o:dir` or `-odir`, whatever the case."""
    found = [args[i + 1] for i, arg in enumerate(args[:-1]) if arg.lower() in names]
    return found + [a[len(n):].lstrip("=:") for a in args for n in names if a.lower().startswith(n) and len(a) > len(n)]


def written(cw, args):
    """The paths a command would create, change or delete (for a copy, its destination only)."""
    paths = positional(args)
    if cw in COPIES:
        given = flag_values(args, ("-destination", "-t", "--target-directory"))
        return given or (paths[1:2] if cw == "robocopy" else paths[-1:])
    if (cw == "sed" and any(re.fullmatch(r"-\w*i\w*|--in-place.*", a) for a in args)) \
            or (cw == "find" and "-delete" in args):
        return paths
    return paths if cw in CHANGES else flag_values(args, FLAGS[cw]) if cw in FLAGS else []


def launches(word, cw, args, ctx):
    link = re.compile(rf"steam://\S*\b{ctx['app']}\b|-applaunch[\s,]+['\"]?{ctx['app']}\b", re.I)
    if base(word) == ctx["exe"] or (word.lower().startswith("steam://") and link.search(word)):
        return True
    return cw in LAUNCHERS and (bool(link.search(" ".join(args))) or any(base(a) == ctx["exe"] for a in args))


def scripted(cw, args, state, ctx):
    """(rule, what) for inline code or a heredoc of an interpreter that writes into a folder or starts the game."""
    if cw not in ("python", "python3", "py", "node", "perl", "ruby"):
        return None
    code = " ".join(re.sub(r"\x01(\d+)\x01", lambda m: state["bodies"][int(m[1])], arg) for arg in args)
    code = code.replace("\\\\", "/").replace("\\", "/").lower()
    for name in ("saves", "game"):
        if any(root in code for root in ctx[name]) and WRITES.search(code):
            return f"{name}-folder", f"{cw} code that writes there"
    if ctx["exe"] in code and re.search(r"\b(?:startfile|popen|system|run|call|spawn|exec\w*)\b", code):
        return "launch-game", f"{cw} code that starts the game"
    return None


def git_parts(args):
    """(subcommand, its arguments, the -c settings) of a git command line."""
    config, i = {}, 0
    while i < len(args) and args[i].startswith("-"):
        if args[i] == "-c" and i + 1 < len(args):
            config.update([args[i + 1].lower().partition("=")[::2]])
        i += 2 if args[i] in ("-c", "-C", "--git-dir", "--work-tree") else 1
    return (args[i].lower(), args[i + 1:], config) if i < len(args) else (None, [], config)


def destructive(sub, rest):
    force = any(re.fullmatch(r"-[a-zA-Z]*f[a-zA-Z]*", a) or a.startswith("--force") for a in rest)
    dry = any(re.fullmatch(r"-[a-zA-Z]*n[a-zA-Z]*", a) or a == "--dry-run" for a in rest)
    first = next((a for a in rest if not a.startswith("-")), "")
    staged_only = ("--staged" in rest or "-S" in rest) and "--worktree" not in rest and "-W" not in rest
    if sub == "reset" and "--hard" in rest:
        return "git reset --hard"
    if sub == "clean" and not dry:
        return "git clean"
    if sub == "stash" and first not in ("list", "show"):
        return "git stash"
    if sub == "push" and (force or any(a.startswith("+") for a in rest)):
        return "a forced git push"
    if sub in ("checkout", "switch") and (force or "--" in rest or "--discard-changes" in rest or "." in rest[:1]):
        return f"git {sub} that overwrites files"
    return "git restore of files" if sub == "restore" and not staged_only else None


def credits(sub, args, config, state, ctx):
    """True when a commit, tag, pull request or release credits an agent or names another author or committer."""
    texts = [re.sub(r"\x01(\d+)\x01", lambda m: state["bodies"][int(m[1])], arg) for arg in args]
    for path in flag_values(args, ("-f", "--file", "--body-file", "--notes-file")):  # git -F, gh -F
        with contextlib.suppress(OSError):
            texts.append(Path(norm(path, state["cwd"], state["vars"])).read_text(encoding="utf-8", errors="replace"))
    if any(CREDIT.search(text) for text in texts):
        return True
    if sub == "gh":
        return False
    name, email = ctx["identity"]()
    given = {k: v for k, v in config.items() if re.fullmatch(r"(user|author|committer)\.(name|email)", k)}
    given.update({k: v for k, v in state["vars"].items() if re.fullmatch(r"git_(author|committer)_(name|email)", k)})
    for value in flag_values(args, ("--author",)):
        parsed = re.fullmatch(r"(?s)\s*(.*?)\s*(?:<(.*)>)?\s*", value)
        given.update({"author.name": parsed[1], "author.email": parsed[2] or ""})
    return any(expected and value.strip() and value.strip().lower() != expected.lower()
               for key, value in given.items() for expected in [email if key.endswith("email") else name])


def run_inside(cw, args):
    """Segments of the command that a shell wrapper (bash -c, cmd /c, powershell -Command, iex) runs, or None."""
    if cw in EVAL:
        rest = args
    elif cw in RUN_FLAGS:
        at = next((i for i, a in enumerate(args) if re.fullmatch(RUN_FLAGS[cw], a)), None)
        if at is None:
            return None
        rest = args[at + 1:]
    else:
        return None
    if len(rest) > 1 and (cw in EVAL or cw in ("cmd", "powershell", "pwsh")):
        return [rest]  # the words themselves are the command
    return split(rest[0]) if rest else []


def check(segment, ctx, depth, state):
    """(rule, what) when this one command is forbidden."""
    for i, word in enumerate(segment[:-1]):
        where = zone(segment[i + 1], ctx, state) if word == REDIRECT else None
        if where:
            return f"{where}-folder", f"redirecting into {segment[i + 1]}"
    segment = [w for i, w in enumerate(segment) if w != REDIRECT and (i == 0 or segment[i - 1] != REDIRECT)]
    while segment and (re.fullmatch(r"\w+=.*", segment[0]) or base(segment[0]).removesuffix(".exe") in WRAPPERS):
        segment = segment[1:]
    if not segment:
        return None
    word, args = segment[0], segment[1:]
    cw = base(word).removesuffix(".exe")
    inside = run_inside(cw, args)
    if inside is not None:
        return scan_segments(inside, ctx, depth + 1, state) if depth < 3 else None
    if cw in ("python", "python3", "py"):
        for at, arg in enumerate(args):
            if base(arg) == "vrdev.py" and args[at + 1:at + 3] in (["game", "first"], ["game", "open"], ["game", "serve"],
                                                                   ["game", "try"]):
                import machine
                import runner
                try:
                    mode = args[at + 2]  # try asks the owner to serve: the same standing permission, nothing more
                    runner.allowed(ctx["settings"], first=mode == "first", interactive=mode == "open",
                                   serve=mode in ("serve", "try"))
                except machine.Failed as error:
                    return "launch-game", str(error)
    if launches(word, cw, args, ctx):
        return "launch-game", "starting the game"
    if scripted(cw, args, state, ctx):
        return scripted(cw, args, state, ctx)
    if cw in ("cd", "chdir", "pushd", "set-location", "sl") and positional(args):
        state["cwd"] = norm(positional(args)[0], state["cwd"], state["vars"])
    dotnet = re.match(r"\[(?:system\.)?io\.(?:file|directory)\]::(?!read|exists|get|open)", word, re.I)
    for path in [a.strip(",()") for a in [word.split("(", 1)[-1]] + args] if dotnet else written(cw, args):
        where = zone(path, ctx, state)
        if where:
            return f"{where}-folder", f"{word.split('(')[0] if dotnet else cw} on {path}"
    if cw == "git":
        sub, rest, config = git_parts(args)
        if destructive(sub, rest):
            return "destructive-git", destructive(sub, rest)
        if sub in ("commit", "tag") and credits(sub, args, config, state, ctx):
            return "agent-credit", f"git {sub}"
    publishing = [a.lower() for a in positional(args)[:2]]
    if cw == "gh" and publishing in (["pr", "create"], ["pr", "edit"], ["release", "create"]) \
            and credits("gh", args, {}, state, ctx):
        return "agent-credit", "gh " + " ".join(publishing)
    return None


def scan_segments(segments, ctx, depth, state):
    return next(filter(None, (check(segment, ctx, depth, state) for segment in segments)), None)


def scan(command, ctx, depth=0, state=None):
    """(rule, what) for the first forbidden thing in a shell command, or None."""
    state = state or {"cwd": ctx["cwd"], "vars": {}, "bodies": []}
    bodies = state["bodies"]  # a heredoc leaves a placeholder word in its command, so only that command reads it
    command = HEREDOC.sub(lambda m: bodies.append(m[4] or "") or f" \x01{len(bodies) - 1}\x01{m[3]}", command)
    command = HERESTRING.sub(lambda m: bodies.append(m[2]) or f"'\x01{len(bodies) - 1}\x01'", command)
    state["vars"].update({m[1].lower(): m[2].strip("\"'") for m in ASSIGN.finditer(command)})
    for inner in re.findall(r"\$\(([^()]*)\)", command) if depth < 3 else []:
        found = scan(inner, ctx, depth + 1, state)
        if found:
            return found
    return scan_segments(split(command), ctx, depth, state)


def evaluate(payload, root=ROOT, identity=None):
    """The message that blocks this tool call, or None."""
    tool, given = payload.get("tool_name"), payload.get("tool_input") or {}
    if tool not in SHELLS | FILE_TOOLS:
        return None
    ctx = context(root, payload.get("cwd"), identity)
    if tool in FILE_TOOLS:
        path = given.get("file_path") or given.get("notebook_path") or ""
        where = zone(path, ctx, {"cwd": ctx["cwd"], "vars": {}}) if path else None
        found = (f"{where}-folder", f"writing {path}") if where else None
    else:
        found = scan(str(given.get("command") or ""), ctx)
    return f"[guard:{found[0]}] Blocked {found[1][:100]}. {MESSAGES[found[0]]}" if found else None


def main():
    try:
        message = evaluate(json.loads(sys.stdin.buffer.read().decode("utf-8", "replace") or "{}"))
    except Exception as error:  # a broken guard must not stop work
        print(f"guard: internal error, the call was allowed: {error!r}", file=sys.stderr)
        return 0
    if message:
        print(message, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
