"""One checkout, one Ninja tree per preset. CTest selects cases and CMake owns their dependencies."""
import ctypes
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from xml.etree import ElementTree

import bench_log
import kept
import machine
import simulator


def step_back():
    """This program and all that it starts from now on give way to whatever Marco does on this PC. False: Windows refused."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    kernel.SetPriorityClass.argtypes = ctypes.c_void_p, ctypes.c_uint32
    return bool(kernel.SetPriorityClass(kernel.GetCurrentProcess(), subprocess.BELOW_NORMAL_PRIORITY_CLASS))


def build_slots(presets, env):
    """Share cores between builds and leave headroom on larger machines."""
    cores = getattr(os, "process_cpu_count", os.cpu_count)() or 2
    available = cores - cores // 4 if cores >= 8 else cores
    slots = max(1, available // presets)
    env.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", str(slots))
    return slots


def workers(presets, env):
    """Set the build budget and bound simultaneous graphics sessions separately."""
    slots = build_slots(presets, env)
    jobs = env.get("CTEST_PARALLEL_LEVEL") or str(min(slots, 4))
    if not re.fullmatch(r"[1-9][0-9]*", jobs):
        raise machine.Failed("CTEST_PARALLEL_LEVEL must be a positive number of workers")
    return jobs


def headset(lab, tools, env):
    with machine.exclusive(lab / "xr-sim.lock"):
        folder = simulator.prepare(lab, tools, env, machine.step)
    if simulator.is_ignored(folder):
        raise machine.Failed("OpenXR ignores the simulator in an administrator terminal; run this in a normal one")
    return folder


def toolchain_identity(env):
    names = ("VCTOOLSVERSION", "VCTOOLSINSTALLDIR", "WINDOWSSDKVERSION", "WINDOWSSDKDIR",
             "UCRTVERSION", "UNIVERSALCRTSDKDIR")
    identity = {name: env.get(name) for name in names}
    compiler = shutil.which("cl.exe", path=env.get("PATH", ""))
    if compiler:
        path = Path(compiler).resolve()
        info = path.stat()
        identity["cl"] = [str(path), info.st_size, info.st_mtime_ns]
    return identity


def alone(lab):
    """The turn to run tests that time things or use the graphics card. One suite at a time on this machine, whatever the
    worktree: several at once make each other fail."""
    return machine.exclusive(lab / "tests.lock", timeout=3600)


def test_filter(pattern):
    return ["-L", "^replay$"] if pattern == "--replays" else ["-R", pattern]


class Build:
    def __init__(self, preset, settings, tools, env):
        if preset not in machine.PRESETS:
            raise machine.Failed(f"{preset}: the builds are {', '.join(machine.PRESETS)}")
        self.preset, self.tools, self.env = preset, tools, env
        self.replay_dir = settings.get("replay_dir", "")
        self.output = machine.build_dir(machine.ROOT, settings) / preset
        self.tree = machine.compile_dir(machine.ROOT, settings) / preset  # the same folder, as CMake, Ninja and CTest name it
        self.lab = machine.lab_dir(machine.ROOT, settings)
        self.tests, self.ledger = {}, kept.Ledger(self.output / "passed.json")

    def lock(self):
        return machine.exclusive(self.output / "vrdev.lock")

    def step(self, name, command, env=None):
        machine.step(f"{self.preset}: {name}", command, machine.ROOT, self.env if env is None else env)

    def configure(self):
        output = self.tree
        command = [self.tools["cmake"], "--preset", self.preset, "-B", output,
                   f"-DCMAKE_MAKE_PROGRAM={self.tools['ninja']}", f"-DDS2VR_DEPS_DIR={self.lab / 'deps'}",
                   f"-DDS2VR_REPLAY_DIR:PATH={self.replay_dir}"]
        # Set the launchers explicitly for this tree. Inheriting them into CMake's temporary
        # try_compile projects would cache feature probes, including intentional compile failures.
        config_env = self.env.copy()
        for language in ("C", "CXX"):
            name = f"CMAKE_{language}_COMPILER_LAUNCHER"
            command.append(f"-D{name}={config_env.pop(name, '')}")
        # Ninja tracks CMake inputs and source globs, but does not reapply presets or command line options.
        key = dict(command=list(map(str, command)),
                   presets=(machine.ROOT / "CMakePresets.json").read_text(encoding="utf-8"),
                   toolchain=toolchain_identity(config_env))
        stamp = output / "vrdev-config.json"
        with machine.exclusive(self.lab / "deps.lock"):  # the initial FetchContent downloads are shared
            try:
                previous = json.loads(stamp.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                previous = None
            files = ("CMakeCache.txt", "build.ninja", "CMakeFiles/rules.ninja")
            if previous == key and all((output / name).is_file() for name in files):
                # Refresh CTest metadata before asking for a selection, including newly added test files.
                self.step("refresh", [self.tools["ninja"], "-C", output, "build.ninja"], config_env)
            else:
                previous = previous if isinstance(previous, dict) else {}
                # CMake keeps its old compiler and feature probes on a normal reconfigure, and refuses a tree that it made
                # under another name.
                if (output / "CMakeCache.txt").is_file() and (previous.get("toolchain") != key["toolchain"] or
                                                              str(output) not in previous.get("command", ())):
                    command.insert(1, "--fresh")
                stamp.unlink(missing_ok=True)
                self.step("configure", command, config_env)
                stamp.write_text(json.dumps(key), encoding="utf-8")
        machine.check_header_tracking(output)

    def build(self, targets=()):
        selection = ["--target", *targets] if targets else []
        self.step("build", [self.tools["cmake"], "--build", self.tree, *selection, "--", "-k", "0"])

    def select(self, pattern):
        # CTest must interpret the regex both times. A clean tree has no executables to inspect yet.
        command = [self.tools["ctest"], "--test-dir", self.tree, "--show-only=json-v1", *test_filter(pattern)]
        result = subprocess.run(command, env=self.env, capture_output=True, text=True, encoding="utf-8")
        try:
            if result.returncode:
                raise ValueError
            tests = json.loads(result.stdout)["tests"]
        except (ValueError, KeyError):
            raise machine.Failed(f"CTest could not list {pattern}: {result.stderr or result.stdout}")
        self.serial = set()
        cases = {}
        for test in tests:
            name = test["name"]
            labels = next((p["value"] for p in test["properties"] if p["name"] == "LABELS"), [])
            if sorted(labels) == ["replay", "unit"]:
                labels = ["unit"]
            if not re.fullmatch(r"[a-zA-Z0-9_-]+", name) or labels not in (["sim"], ["unit"]):
                raise machine.Failed(f"expected a named unit or simulator test: {name}")
            cases[name] = labels[0]
            self.tests[name] = test
            if any(p["name"] == "RUN_SERIAL" and p["value"] for p in test["properties"]):
                self.serial.add(name)
        if not cases:
            raise machine.Failed(f"no tests match {pattern}")
        return cases

    def keys(self, cases):
        """{case: the seal of everything it depends on}, without the cases that have none. Read once the build is done."""
        known = [name for name in cases if self.tests.get(name, {}).get("command")]
        if not known:
            return {}
        shared, tree = kept.common(self.env, toolchain_identity(self.env), self.lab), kept.Tree(machine.ROOT)
        keys = {name: kept.case_key(self.tests[name], shared, self.tree, tree) for name in known}
        return {name: key for name, key in keys.items() if key}

    def green(self, cases):
        """{case: its kept result} of those that passed with exactly what they depend on now."""
        rows = self.ledger.rows()
        return {name: rows[name] for name, key in self.keys([n for n in cases if n in rows]).items() if rows[name]["key"] == key}

    def keep(self, report, keys):
        """Keep what passed in a new report, unless something it depends on changed while it ran."""
        try:
            passed = [name for name, outcome in bench_log.cases(report).items() if outcome == "pass"]
            same = [name for name, key in self.keys(passed).items() if keys.get(name) == key]
            made = kept.origin(machine.ROOT) if same else {}
            self.ledger.change((), {name: dict(key=keys[name], **made) for name in same})
        except (OSError, ValueError, ElementTree.ParseError, KeyError) as problem:
            print(f"[warn] {self.preset}: this run keeps no greens: {problem}", file=sys.stderr)

    def run(self, cases, jobs, pattern=None, *, report=None):
        if pattern is None and set(cases.values()) != {"unit", "sim"}:
            raise machine.Failed(f"{self.preset}: check needs both unit and sim tests")
        env = self.env
        pictures = self.output / "simulator"
        if "sim" in cases.values():
            runtime = headset(self.lab, self.tools, env)
            pictures.mkdir(exist_ok=True)
            for name, level in cases.items():
                if level == "sim":
                    simulator.remove(pictures / name)
            env = simulator.environment(runtime, pictures, env)
        command = [self.tools["ctest"], "--test-dir", self.tree, "-j", jobs, "--output-on-failure", "--no-tests=error"]
        if pattern is not None:
            command.extend(test_filter(pattern))
        if report is None:
            report = self.output / ("check.xml" if pattern is None else "test.xml")
        command.extend(["--output-junit", report])
        count = len(cases)
        bench_log.seed(self.output)
        before, keys = bench_log.stamp(report), self.keys(cases)
        self.ledger.change(cases)  # what fails or never ends keeps nothing
        try:
            self.step(f"{count} {'test' if count == 1 else 'tests'}, {jobs} slots", command, env)
        finally:
            bench_log.remember(report, before)
            if keys and bench_log.stamp(report) not in (None, before):
                self.keep(report, keys)
