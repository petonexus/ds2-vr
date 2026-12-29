"""python -E -m tools.module_trace <file of tools/tests> <report>: one module of the tool tests, as unittest runs it, and a
report of every file it read and whether it started a program. Its green counts for exactly those files (tool_tests.py)."""
import json
import os
import sys
import tempfile
import unittest

# What Python tells an audit hook, and which argument is the path. It says nothing when a program only asks whether a file
# is there, so the key of every module has the names of all project files as well.
READS = {"open": 0, "compile": 1, "os.listdir": 0, "os.scandir": 0, "shutil.copyfile": 0, "_winapi.CopyFile2": 0,
         "_winapi.CreateFile": 0, "ctypes.dlopen": 0, "sqlite3.connect": 0}
STARTS = ("subprocess.Popen", "_winapi.CreateProcess", "os.system", "os.startfile", "os.spawn", "os.exec")


class Trace:
    def __init__(self):
        self.paths, self.programs = {os.path.abspath(__file__)}, False
        self.absolute, self.temporary = os.path.abspath, os.path.realpath(tempfile.gettempdir())  # before a test replaces them

    def __call__(self, event, given):
        if event in READS:
            path = given[READS[event]]
        elif event == "exec":
            path = getattr(given[0], "co_filename", None)  # the source of a module, also when Python read its compiled copy
        else:
            self.programs = self.programs or event in STARTS
            return
        if path is None and event in ("os.listdir", "os.scandir"):
            path = "."
        if isinstance(path, (str, bytes, os.PathLike)):
            path = os.fsdecode(path)
            if path and path[0] != "<":
                self.paths.add(self.absolute(path))

    def told(self):
        """Without temporary files, compiled copies, devices and what comes with this Python, whose version is in the key."""
        def counts(path):
            low, parts = os.path.normcase(path), path.split(os.sep)
            inside = lambda folder: low.startswith(os.path.normcase(folder) + os.sep)
            return not (inside(self.temporary) or "__pycache__" in parts or low.startswith("\\\\.\\") or
                        inside(sys.base_prefix) and "site-packages" not in parts)
        return sorted(filter(counts, set(self.paths)))


def main(module, report):
    trace = Trace()
    sys.argv = ["python -m unittest"]
    sys.addaudithook(trace)
    result = unittest.TextTestRunner().run(unittest.defaultTestLoader.discover("tools/tests", pattern=module))
    with open(report, "w", encoding="utf-8") as file:
        json.dump(dict(tests=result.testsRun, reads=trace.told(), programs=trace.programs), file)
    return not result.wasSuccessful()


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
