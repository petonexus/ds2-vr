"""put the mod in the game folder, by hash; `install player` puts the players' own DLL there"""
import install
import machine
import runner


def run(kind="loader"):
    if kind not in ("loader", "player"):
        raise machine.Failed("install, or install player")
    return install.command("install", machine, runner.allowed, player=kind == "player")
