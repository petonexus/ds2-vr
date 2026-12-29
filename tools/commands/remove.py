"""take the mod out of the game folder and leave it as it was"""
import install
import machine


def run():
    return install.command("remove", machine)
