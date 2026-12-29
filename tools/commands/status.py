"""what is installed in the game folder"""
import install
import machine


def run():
    return install.command("status", machine)
