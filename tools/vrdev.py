"""The one command for working on the mod: python tools/vrdev.py <command>.

Each command is a file in tools/commands: its first lines say what it does, and run(*arguments) does it. Only install and
remove write to the game folder.
"""
import importlib
import inspect
import sys
from pathlib import Path

import machine

COMMANDS = sorted(path.stem for path in (Path(__file__).parent / "commands").glob("*.py"))


def load(name):
    return importlib.import_module(f"commands.{name}")


def usage():
    lines = [f"    {name:<9} {' '.join(load(name).__doc__.split())}" for name in COMMANDS]
    return "python tools/vrdev.py <command>\n\n" + "\n".join(lines)


def main(argv=None):
    name, *arguments = (sys.argv[1:] if argv is None else argv) or ["help"]
    if name not in COMMANDS:
        print(usage())
        return 0 if name in ("help", "-h", "--help") else 2
    run = load(name).run
    try:
        inspect.signature(run).bind(*arguments)
    except TypeError:
        print(f"{name}: wrong arguments\n\n{usage()}", file=sys.stderr)
        return 2
    try:
        return run(*arguments)
    except machine.Failed as failure:
        print(f"[FAIL] {failure}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
