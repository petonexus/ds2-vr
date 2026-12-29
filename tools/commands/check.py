"""everything that works without opening the game: project limits, tool tests, signatures, x64 build, unit
and simulator tests, and the tests once more with AddressSanitizer. A test that passed runs again only when something it
depends on has changed; check all runs every one. Use check unit for a partial check without a runtime or stand-in"""
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
import threading
import time
import traceback
from xml.etree import ElementTree

import bench_log
import limits
import machine
import native
import signatures
import tool_tests


class Account:
    """The short list at the end: what ran, what was kept from before and what failed."""
    def __init__(self):
        self.ran, self.kept, self.failed = [], [], {}

    def block(self, name, ran, green=None, failed=()):
        self.ran.append(f"{name}: {ran}")
        greens = defaultdict(list)
        for row in (green or {}).values():
            greens[row.get("commit", "unknown")].append(row.get("at", "at an unknown time"))
        self.kept += [f"{name}: {len(times)} from {commit}, {max(times).replace('T', ' ')}" for commit, times in greens.items()]
        if failed:
            self.failed[name] = ", ".join(failed)

    def watch(self, name, action):
        """Run a block and name it in the list even when it ends before it has an account of its own."""
        try:
            action()
        except BaseException:
            self.failed.setdefault(name, "stopped before its tests, see above")
            raise

    def lines(self, again):
        failed = [f"{name}: {what}" for name, what in self.failed.items()]
        rows = dict(ran=self.ran, kept=self.kept, failed=failed,
                    again=[f"{again} (it runs what has no kept green)"] if failed else [])
        return "\n".join(f"  {title:<7}{item}" for title, items in rows.items() for item in items)


def parallel(tasks):
    """Side by side. One that fails, or breaks, never stops the others."""
    failures = []
    with ThreadPoolExecutor(max_workers=len(tasks)) as pool:
        for task in [pool.submit(action) for action in tasks]:
            try:
                task.result()
            except machine.Failed as error:
                failures.append(str(error))
            except Exception as error:
                failures.append("".join(traceback.format_exception(error)))
    if failures:
        raise machine.Failed("\n".join(failures))


def project():
    errors = limits.check(machine.ROOT)
    if errors:
        raise machine.Failed("project limits:\n" + "\n".join(f"  {error}" for error in errors))
    print("[  ok] project limits")

    try:
        print(signatures.check(machine.ROOT, machine.game_record(), machine.local_settings(), machine.identify_exe))
    except signatures.Mismatch as problem:
        raise machine.Failed(str(problem))


def join_reports(output, parts, expected):
    """Keep one JUnit report per preset. Never combine a previous run with a partial one."""
    reports = [ElementTree.parse(path).getroot() for path in parts]
    suite = reports[0]
    for other in reports[1:]:
        for key in ("tests", "failures", "disabled", "skipped"):
            suite.set(key, str(int(suite.get(key, 0)) + int(other.get(key, 0))))
        suite.set("time", str(float(suite.get("time", 0)) + float(other.get("time", 0))))
        suite.extend(other.findall("testcase"))
    if sorted(case.get("name") for case in suite.findall("testcase")) != sorted(expected):
        raise machine.Failed("CTest reported missing, duplicate or unexpected cases")
    ElementTree.ElementTree(suite).write(output, encoding="utf-8", xml_declaration=True)


def unit_cases(build):
    """No runtime, host or stand-in process. Loader unit tests and the image judge are standalone."""
    cases = {name: level for name, level in build.select(".").items() if level == "unit" and
             (not name.startswith(("live_", "loader_")) or name in ("loader_loader", "loader_exports"))}
    if not cases:
        raise machine.Failed("no standalone unit tests")
    return cases


def outcomes(report):
    """{case: pass, fail or skipped} of a new report. A case that never started has none."""
    try:
        found = bench_log.cases(report)
        for case in ElementTree.parse(report).getroot().findall("testcase"):
            skipped = case.find("skipped")
            if skipped is not None and skipped.get("message", "").startswith("SKIP_"):
                found[case.get("name")] = "skipped"
        return found
    except (OSError, ValueError, KeyError, ElementTree.ParseError):
        return {}


class Plan:
    """One preset of a check: its cases, those with a green that still counts, and the CTest runs for the rest."""
    def __init__(self, build, fresh, unit):
        self.build, self.unit, self.parts = build, unit, []
        self.cases = unit_cases(build) if unit else build.select(".")
        if not unit and set(self.cases.values()) != {"unit", "sim"}:
            raise machine.Failed(f"{build.preset}: check needs both unit and sim tests")
        self.green = {} if fresh else build.green(self.cases)
        self.todo = {name: level for name, level in self.cases.items() if name not in self.green}
        self.report = build.output / ("unit.xml" if unit else "check.xml")
        bench_log.seed(build.output)
        self.report.unlink(missing_ok=True)

    def part(self, serial):
        return {name: level for name, level in self.todo.items() if (name in self.build.serial) == serial}

    def run(self, cases, name, jobs):
        report = self.build.output / f"{name}.xml"
        report.unlink(missing_ok=True)
        self.parts.append(report)
        self.build.run(cases, str(jobs), "^(" + "|".join(cases) + ")$", report=report)

    def close(self, account):
        found = {name: result for part in self.parts for name, result in outcomes(part).items()}
        account.block(self.build.preset, f"{len(self.todo)} of {len(self.cases)} tests", self.green,
                      [name for name in self.todo if found.get(name) not in ("pass", "skipped")])
        try:
            if self.todo:
                join_reports(self.report, self.parts, self.todo)
        except (OSError, ValueError, ElementTree.ParseError, machine.Failed) as error:
            raise machine.Failed(f"cannot assemble {self.report}: {error}")


def rounds(plans, jobs):
    """The CTest runs, one round after another: (plan, cases, report, slots) of those side by side."""
    if len(plans) < 2 or jobs == 1 or plans[0].unit:
        return [[(plan, plan.todo, plan.report.stem, jobs)] for plan in plans if plan.todo]
    ordinary = [(plan, plan.part(False)) for plan in plans if plan.part(False)]
    # RUN_SERIAL only covers one CTest process. Finish both ordinary batches before timing either preset.
    timed = [[(plan, plan.part(True), "serial", jobs)] for plan in plans if plan.part(True)]
    if len(ordinary) < 2:
        return [[(plan, cases, "parallel", 2 * jobs)] for plan, cases in ordinary] + timed
    (quick, fast), (slow, cases) = ordinary
    if len(cases) < 4 * jobs:
        return [[(quick, fast, "parallel", jobs), (slow, cases, "parallel", jobs)]] + timed
    # AddressSanitizer takes about twice as long. Its second half waits for the other preset and gets the slots of both.
    first, second = ({name: cases[name] for name in list(cases)[start::2]} for start in (0, 1))
    return [[(quick, fast, "parallel", jobs), (slow, first, "parallel", jobs)], [(slow, second, "rest", 2 * jobs)]] + timed


def run_tests(plans, jobs, account, quiet):
    failures = []

    def attempt(*tasks):
        try:
            parallel(tasks)
        except machine.Failed as error:
            failures.append(str(error))

    for batch in rounds(plans, jobs):
        if batch[0][2] == "serial":
            quiet()
        attempt(*(lambda plan=plan, rest=rest: plan.run(*rest) for plan, *rest in batch))
    for plan in plans:
        attempt(lambda: plan.close(account))
    if failures:
        raise machine.Failed("\n".join(failures))


def run(preset=None):
    unit, fresh = preset == "unit", preset == "all"
    again = "python tools/vrdev.py check" + (f" {preset}" if preset and not fresh else "")
    if unit:
        print("[  --] partial check: no simulator, live or stand-in tests")
    if unit or fresh:
        preset = None
    if preset and preset not in machine.PRESETS:
        raise machine.Failed("unknown preset")
    native.step_back()
    tools, env = machine.toolchain()
    settings = machine.local_settings()
    presets = [preset] if preset else machine.PRESETS
    jobs = int(native.workers(len(presets), env))
    modules = tool_tests.workers(native.build_slots(len(presets), env), env)
    builds = [native.Build(name, settings, tools, env) for name in presets]
    account, tools_ended, started = Account(), threading.Event(), time.monotonic()

    def static():
        project()
        account.block("limits and signatures", "all")

    def tool_block():
        begun = time.monotonic()
        try:
            ran, green, failed = tool_tests.run(machine.ROOT, builds[0].output.parent, modules, fresh)
        finally:
            tools_ended.set()
        tests = sum(ran.values()) + sum(row.get("tests", 0) for row in green.values())
        account.block("tool tests", f"{len(ran)} of {len(ran) + len(green)} modules, {tests} tests in all", green, sorted(failed))
        if failed:
            raise machine.Failed("\n".join(f"tool tests: {name} failed:\n{text}" for name, text in sorted(failed.items())))
        print(f"[  ok] tool tests: {len(ran)} modules ({time.monotonic() - begun:.1f}s)")

    def compile_all(build):
        build.configure()
        if unit:
            build.build(["loader_dll", "mod_dll", "player_dll", "camera_window",
                         *(f"for_test_{name}" for name in unit_cases(build))])
        else:
            build.build()

    def suites():
        plans, failures = {}, []

        def prepare(build):
            compile_all(build)
            plans[build.preset] = Plan(build, fresh, unit)

        # Keep timing-sensitive tests away from a full compile in the other preset.
        with ExitStack() as locks:
            for build in builds:
                locks.enter_context(build.lock())
            try:  # a preset that does not compile stops only its own tests
                parallel([lambda b=b: account.watch(b.preset, lambda: prepare(b)) for b in builds])
            except machine.Failed as error:
                failures.append(str(error))
            ready = [plans[build.preset] for build in builds if build.preset in plans]
            try:
                with native.alone(builds[0].lab) if any(plan.todo for plan in ready) else ExitStack():
                    run_tests(ready, jobs, account, tools_ended.wait)
            except machine.Failed as error:
                failures.append(str(error))
        if failures:
            raise machine.Failed("\n".join(failures))

    try:
        parallel([lambda: account.watch("limits and signatures", static), lambda: account.watch("tool tests", tool_block), suites])
    except machine.Failed as error:
        raise machine.Failed(f"{error}\n\ncheck failed after {time.monotonic() - started:.0f}s\n{account.lines(again)}")
    print(f"[  ok] check ({time.monotonic() - started:.0f}s)\n{account.lines(again)}")
    return 0
