"""what this machine can do"""
import datetime as dt
import shutil
from pathlib import Path

import machine
import runner


def run():
    settings, record = machine.local_settings(), machine.game_record()
    can_build = True

    def line(state, what, detail):
        print(f"[{state:>4}] {what}: {detail}")

    vs = machine.visual_studio()
    line("ok" if vs else "MISS", "C++ compiler", vs or "install Visual Studio Build Tools with C++")
    tools = machine.build_tools(vs)
    missing = [name for name, path in tools.items() if not path]
    line("MISS" if missing else "ok", "CMake and Ninja", f"missing {', '.join(missing)}" if missing else "found")
    can_build = bool(vs) and not missing

    exe = Path(settings["game_dir"]) / record["game"]["exe"] if "game_dir" in settings else None
    if exe is None:
        line("--", "Game", "not set; building and unit tests work without it")
    elif not exe.is_file():
        line("MISS", "Game", f"{exe} does not exist")
    else:
        version = machine.identify_exe(exe, record)
        line("ok" if version else "WARN", "Game", version or "this machine.build is not in game.toml; its hook map does not exist")
        open_now = machine.running(record["game"]["processes"])
        line("WARN" if open_now else "ok", "Game process", "running" if open_now else "closed")

    if "screen_lock" in settings:
        held = machine.lock_holder(settings["screen_lock"])
        if held:
            owner, end = held
            until = f" until {dt.datetime.fromtimestamp(end):%Y-%m-%d %H:%M}" if end else ""
            try:
                runner.allowed(settings, first=True)
            except machine.Failed:
                try:
                    approval = runner.allowed(settings, interactive=True)
                except machine.Failed:
                    line("HELD", "Screen", f"{owner}{until}; do not open the game")
                else:
                    deadline = dt.datetime.fromtimestamp(approval["end"])
                    line("ok", "Screen", f"one game open until {deadline:%Y-%m-%d %H:%M}; {owner}'s hold remains{until}")
            else:
                line("ok", "Screen", f"free only for one game first run; {owner}'s shared hold remains{until}")
        else:
            line("ok", "Screen", "free")

    if "lab_dir" in settings and "screen_lock" in settings:
        try:
            standing = runner.allowed(settings, serve=True)
            end = dt.datetime.fromtimestamp(standing["until"]) if "until" in standing else None
            limit = f" until {end:%Y-%m-%d %H:%M:%S}" if end else ""
            line("ok", "Standing", f"game serve and game try may open the game: Marco, {standing['date']}{limit}")
        except machine.Failed as why:
            line("--", "Standing", str(why))

    lab = Path(settings["lab_dir"]) if "lab_dir" in settings else None
    if lab is None:
        line("--", "Lab folder", "not set; builds go to machine.build/ in this checkout")
    elif not lab.is_dir():
        line("MISS", "Lab folder", f"{lab} does not exist")
    else:
        free = shutil.disk_usage(lab).free
        line("ok" if free > machine.LOW_DISK else "WARN", "Lab folder", f"{lab}, {machine.gib(free)} free")
        evidence = machine.folder_size(lab / "evidence")
        line("ok" if evidence <= machine.EVIDENCE_CAP else "WARN", "Evidence", f"{machine.gib(evidence)} of {machine.gib(machine.EVIDENCE_CAP)}")

    print("\nReady: python tools/vrdev.py check" if can_build else "\nInstall what is missing to machine.build.")
    return 0 if can_build else 1
