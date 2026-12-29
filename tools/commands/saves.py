"""back up, list, verify, restore and prune the save folder: see saves --help and docs/SAVES.md"""
import machine
import saves


def run(*arguments):
    settings, record = machine.local_settings(), machine.game_record()
    if "lab_dir" not in settings:
        raise machine.Failed("saves need lab_dir in local.toml: a build folder is deleted by builds, and backups must not be")
    return saves.cli(arguments, record["game"]["save_dir"], machine.lab_dir(machine.ROOT, settings) / "saves",
                     lambda: machine.running(record["game"]["processes"]))
