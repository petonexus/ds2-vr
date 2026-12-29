"""The launcher: the page that opens and closes a session in the headset, and the commands it wraps.
Every command and OBS are faked: nothing here opens the game or touches a real OBS."""
import datetime as dt
import http.client
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
from launcher import app, calls, obs, web

ITEMS = [{"id": "walk", "text": "Walk where the headset looks", "mark": None},
         {"id": "hands", "text": "The hands follow the controllers", "mark": None}]
LIST = {"title": "Headset test, 18 December", "items": ITEMS}
TOKEN = "token-of-this-launch"
NOW = dt.datetime(2026, 12, 18, 14, 5, tzinfo=dt.timezone(dt.timedelta(hours=-3)))


LIVE = {"pid": os.getpid(), "created": machine.process_created(os.getpid())}  # a game that is there, for what asks after it


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")
    return path


class Folder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ds2vr-launcher-test-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.lab = self.root / "lab"
        self.lab.mkdir()


class Commands(Folder):
    def test_quality_and_diagnostics_are_scoped_to_each_child(self):
        commands = calls.Calls()
        commands.env.update(DS2VR_EYE_HEIGHT="invalid", DS2VR_OFXR_TRACKING="invalid", DS2VR_HALF_RATE="1")
        for profile, height in [("standard", None), ("detail", "2016"), ("balanced", "1728"), ("light", "1440")]:
            with mock.patch.object(calls.subprocess, "Popen") as popen:
                commands.start("game", "open", "--headset", log=self.root / "out", quality=profile)
            env = popen.call_args.kwargs["env"]
            self.assertEqual(env.get("DS2VR_EYE_HEIGHT"), height)
            self.assertNotIn("DS2VR_OFXR_TRACKING", env)
            self.assertNotIn("DS2VR_HALF_RATE", env)
        with mock.patch.object(calls.subprocess, "Popen") as popen:
            commands.start("game", "open", "--headset", log=self.root / "out", half_rate=True)
        self.assertEqual(popen.call_args.kwargs["env"]["DS2VR_HALF_RATE"], "1")
        self.assertEqual(commands.env["DS2VR_EYE_HEIGHT"], "invalid")

    def test_native_profiles_are_scoped_to_each_child_without_activating_a_bridge(self):
        commands = calls.Calls()
        commands.env.update(DS2VR_ONE_EYE="1", DS2VR_PICTURE="2", DS2VR_OFXR_FLOW="auto+hybrid",
                            DS2VR_EXPLICIT_OFXR="1", DS2VR_LAUNCHER_OFXR="1", DS2VR_OFXR_TRACKING="1")
        for index in (0, 1, 2, None):
            with mock.patch.object(calls.subprocess, "Popen") as popen:
                commands.start("game", "open", "--headset", log=self.root / "out", own_frames=index is not None, picture=index or 0)
            env = popen.call_args.kwargs["env"]
            self.assertFalse({"DS2VR_ONE_EYE", "DS2VR_EXPLICIT_OFXR", "DS2VR_OFXR_FLOW", "DS2VR_OFXR_TRACKING"} & env.keys())
            expected = (None, None, None) if index is None else ("1", str(index), "0")
            self.assertEqual((env.get("DS2VR_OWN_FRAMES"), env.get("DS2VR_PICTURE"), env.get("DS2VR_LAUNCHER_OFXR")), expected)

    def test_what_a_command_printed_becomes_one_answer_that_says_why_when_it_failed(self):
        cases = [(0, '{\n  "ok": true,\n  "running": true\n}\n', "", {"ok": True, "running": True}),
                 (0, 'a line\n{"ok": true, "until": "x"}\n', "", {"ok": True, "until": "x"}),
                 (1, '{"ok": false, "why": "the game says no"}', "", {"ok": False, "why": "the game says no"}),
                 (1, "", "[FAIL] no game with the development host is running\n",
                  {"ok": False, "why": "no game with the development host is running"}),
                 (3, "", "", {"ok": False, "why": "the command ended with code 3"}),
                 (1, "", "Traceback (most recent call last):\nValueError: boom\n", {"ok": False, "why": "ValueError: boom"})]
        for code, out, err, expected in cases:
            with self.subTest(out=out, err=err):
                self.assertEqual(calls.answer(code, out, err), expected)

    def test_a_command_runs_from_the_repository_with_this_python_and_nothing_else_from_outside(self):
        with mock.patch.object(calls.subprocess, "run", return_value=SimpleNamespace(returncode=0, stdout='{"ok": true}', stderr="")) as run:
            self.assertEqual(calls.Calls().run("game", "status"), {"ok": True})
        self.assertEqual(run.call_args.args[0], [sys.executable, "-u", str(machine.ROOT / "tools" / "vrdev.py"), "game", "status"])
        options = run.call_args.kwargs
        self.assertEqual((options["cwd"], options["env"]["PYTHONIOENCODING"], options.get("shell")), (machine.ROOT, "utf-8", None))

    def test_a_command_that_does_not_answer_in_time_says_so(self):
        with mock.patch.object(calls.subprocess, "run", side_effect=subprocess.TimeoutExpired("x", 7)):
            answer = calls.Calls().run("game", "status", timeout=7)
        self.assertFalse(answer["ok"])
        self.assertIn("7", answer["why"])

    def test_the_open_command_has_a_console_of_its_own_and_writes_to_a_file_the_launcher_may_lose(self):
        log = self.root / "launcher.log"
        with mock.patch.object(calls.subprocess, "Popen") as popen:
            calls.Calls().start("game", "open", "--headset", log=log)
        options = popen.call_args.kwargs
        self.assertEqual(popen.call_args.args[0], [sys.executable, "-u", str(machine.ROOT / "tools" / "vrdev.py"),
                                                   "game", "open", "--headset"])
        self.assertEqual((options["cwd"], options["stdin"], options["stderr"], options["stdout"].name),
                         (machine.ROOT, subprocess.DEVNULL, subprocess.STDOUT, str(log)))
        self.assertTrue(options["creationflags"] & subprocess.CREATE_NEW_PROCESS_GROUP)
        self.assertTrue(options["creationflags"] & subprocess.CREATE_NO_WINDOW)


class FakeProcess:
    def __init__(self):
        self.pid, self.returncode, self.done = os.getpid(), None, threading.Event()  # a process that lives, for what is told of it

    def poll(self):
        return self.returncode

    def wait(self, timeout=None):
        self.done.wait(timeout)
        return self.returncode

    def end(self, code=0):
        self.returncode = code
        self.done.set()


class FakeCalls:
    """The vrdev commands answered by hand. `answers` maps the first two or three words to an answer, or to a list of them."""

    def __init__(self, lab, events):
        self.lab, self.events, self.asked, self.started, self.answers = lab, events, [], [], {}
        self.lines, self.process, self.consume, self.refuse_start = [], None, True, None

    def run(self, *words):
        self.asked.append(words)
        window = words[:2] == ("game", "window")
        if window:
            self.events.append("window")
        answer = self.answers.get(words[:3], self.answers.get(words[:2], {"ok": True}))
        if isinstance(answer, list):
            answer = answer.pop(0) if len(answer) > 1 else answer[0]
        if window and answer.get("ok"):
            write(self.lab / "window.json", {"words": words[3], "end": time.time() + 3600})
        return dict(answer)

    def start(self, *words, log, quality="standard", half_rate=False, rehearsal_catalog=None, advanced_graphics=False,
              own_frames=False, picture=0, triple_72=False):
        self.triple_72 = triple_72
        self.display = (quality, picture)
        self.own_frames = own_frames
        self.half_rate = half_rate
        if self.refuse_start:
            raise self.refuse_start
        self.started.append(words)
        self.events.append("open")
        log.write_text("".join(line + "\n" for line in self.lines), encoding="utf-8")
        if self.consume and (self.lab / "window.json").exists():  # the runner takes the window once the bench has let go
            (self.lab / "active.json").unlink(missing_ok=True)
            (self.lab / "window.json").rename(self.lab / "active.json")
        self.process = FakeProcess()
        return self.process


class FakeRecorder:
    """`fail` and `stop_fail` are a Problem with these words; `raises` and `stop_raises` what is none: a bug, or an answer nobody
    expected. A recording that could not be stopped stays ours."""

    def __init__(self, events):
        self.events, self.ours, self.fail, self.stops, self.stop_fail = events, False, None, 0, None
        self.raises = self.stop_raises = None

    def start(self):
        self.events.append("obs")
        if self.raises:
            raise self.raises
        if self.fail:
            raise obs.Problem(self.fail)
        self.ours = True
        return "recording with OBS"

    def stop(self):
        self.stops += 1
        if self.stop_raises:
            raise self.stop_raises
        if self.stop_fail:
            raise obs.Problem(self.stop_fail)
        self.ours = False


class Served(Folder):
    """The launcher behind its real server on this PC, with fake commands and a fake OBS."""

    def setUp(self):
        super().setUp()
        for name in ("interior", "slope"):
            write(self.lab / "scenes" / name / "scene.json", "{}")
        self.events = []
        self.calls, self.recorder = FakeCalls(self.lab, self.events), FakeRecorder(self.events)
        write(self.lab / "screen", f"MARCO {int(time.time()) + 30 * 86400}")  # his hold on the screen: opening needs one
        caching = mock.patch.object(app, "CACHE", 0)
        caching.start()
        self.addCleanup(caching.stop)
        self.launcher = app.Launcher(self.lab, self.calls, self.recorder, screen_lock=self.lab / "screen", retry=0.01, patience=0.5)
        self.server = web.Server(self.launcher, TOKEN, {})
        threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.01}, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.addCleanup(lambda: self.calls.process and self.calls.process.end())

    def call(self, method, path, body=None, *, token=TOKEN, host=None, raw=None):
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        headers = {"Host": host or f"127.0.0.1:{self.server.server_port}"}
        if token is not None:
            headers["X-Launcher-Token"] = token
        data = raw if raw is not None else json.dumps(body).encode() if body is not None else None
        connection.request(method, path, data, headers)
        response = connection.getresponse()
        content = response.read()
        connection.close()
        return response.status, json.loads(content) if "json" in response.getheader("Content-Type", "") else content, response

    def state(self):
        return self.call("GET", "/api/state")[1]

    def open(self, **body):
        return self.call("POST", "/api/open", {"confirm": True, "record": False, "scene": None} | body)[1]

    def nothing_ran(self):
        self.assertEqual((self.calls.asked, self.calls.started, self.events, self.recorder.stops), ([], [], [], 0))


class Safety(Served):
    def test_a_request_for_any_other_host_is_refused_before_anything_is_read(self):
        port = self.server.server_port
        for host in (f"localhost:{port}", "evil.example", "127.0.0.1", f"127.0.0.1:{port + 1}", f"127.0.0.1:{port}.evil.example"):
            for method, path in (("GET", "/"), ("GET", "/api/state"), ("POST", "/api/open"), ("POST", "/api/close")):
                with self.subTest(host=host, path=path):
                    self.assertEqual(self.call(method, path, {"confirm": True} if method == "POST" else None, host=host)[0], 403)
        self.nothing_ran()

    def test_a_post_without_the_token_of_this_launch_does_nothing(self):
        for token in (None, "", "wrong", TOKEN + "x", TOKEN[:-1]):
            for path in ("/api/open", "/api/close"):
                with self.subTest(token=token, path=path):
                    self.assertEqual(self.call("POST", path, {"confirm": True, "record": False, "scene": None}, token=token)[0], 403)
        self.nothing_ran()

    def test_it_listens_on_this_pc_alone(self):
        self.assertEqual(self.server.server_address[0], "127.0.0.1")

    def test_unknown_paths_and_the_wrong_method_are_refused(self):
        self.assertEqual(self.call("GET", "/nope")[0], 404)
        self.assertEqual(self.call("GET", "/api/open")[0], 405)
        self.assertEqual(self.call("POST", "/api/state", {})[0], 405)

    def test_a_body_must_be_a_small_json_object(self):
        for raw, status in ((b"{", 400), (b"[]", 400), (b"x" * 10000, 413), (b"", 400)):
            with self.subTest(raw[:8]):
                self.assertEqual(self.call("POST", "/api/open", raw=raw)[0], status)
        self.nothing_ran()

    def test_only_the_click_that_confirms_opens_and_only_with_a_scene_and_a_choice_it_knows(self):
        bad = [{"confirm": False}, {"confirm": "yes"}, {"confirm": 1}, {"record": "yes"}, {"record": 1}, {"scene": "nope"},
               {"scene": "../interior"}, {"scene": "slope; calc"}, {"scene": ""}, {"scene": 5}, {"scene": ["slope"]}, {"scene": "SLOPE"}]
        for change in bad:
            with self.subTest(change):
                answer = self.open(**change)
                self.assertFalse(answer["ok"])
                self.assertTrue(answer["why"])
        _, answer, _ = self.call("POST", "/api/open", {"scene": None, "record": False})  # no confirm at all
        self.assertFalse(answer["ok"])
        self.nothing_ran()

    def test_the_page_carries_the_token_asks_nothing_of_the_outside_and_never_writes_markup_from_data(self):
        status, page, response = self.call("GET", "/", token=None)
        text = page.decode()
        self.assertEqual((status, response.getheader("Content-Type").split(";")[0]), (200, "text/html"))
        self.assertEqual(text.count(TOKEN), 1)
        self.assertNotIn("{{", text)
        self.assertNotIn("innerHTML", text)
        guide = 'href="https://github.com/tig3rmast3r/OFXR-Bridge/releases" target="_blank" rel="noopener noreferrer"'
        self.assertIn(guide, text)
        self.assertNotRegex(text.replace(guide, ""), r"https?://", "only the explicit guide link can lead outside")
        self.assertIn("default-src 'none'", response.getheader("Content-Security-Policy"))
        for name in ("/api/state", "/api/open", "/api/close", "X-Launcher-Token", "confirm", "Keep the launcher open while recording"):
            self.assertIn(name, text)

    def test_the_type_has_fallbacks_where_the_build_has_none(self):
        text = self.call("GET", "/", token=None)[1].decode()
        self.assertIn("'Barlow Condensed', 'Bahnschrift SemiCondensed', 'Arial Narrow', sans-serif", text)
        self.assertNotIn("@font-face", text)  # no fonts in this lab

    def test_the_type_of_the_panel_is_served_when_the_build_has_it(self):
        weights = {path.stem.split("-")[1]: path for path in (
            write(self.lab / "deps/barlow-condensed-abc/BarlowCondensed-Light.ttf", "light"),
            write(self.lab / "deps/barlow-condensed-abc/BarlowCondensed-Medium.ttf", "medium"),
            write(self.lab / "deps/barlow-condensed-abc/BarlowCondensed-LightItalic.ttf", "slanted"))}
        found = web.find_fonts({"lab_dir": str(self.lab)})
        self.assertEqual(found, {300: weights["Light"], 500: weights["Medium"]})
        self.server.fonts = found
        text = self.call("GET", "/", token=None)[1].decode()
        self.assertIn("font-weight:300;src:url(/font/300.ttf)", text)
        self.assertIn("font-weight:500;src:url(/font/500.ttf)", text)
        status, content, response = self.call("GET", "/font/300.ttf")
        self.assertEqual((status, content, response.getheader("Content-Type")), (200, b"light", "font/ttf"))
        for path in ("/font/400.ttf", "/font/..%2f..%2fchecklist.json", "/font/300", "/font/../api/state"):
            self.assertEqual(self.call("GET", path)[0], 404, path)

    def test_the_build_folder_of_this_checkout_is_searched_too(self):
        build = machine.build_dir(machine.ROOT, {"lab_dir": str(self.lab)})
        path = write(build / "dev/deps/barlow-condensed-abc/BarlowCondensed-Regular.ttf", "regular")
        self.assertEqual(web.find_fonts({"lab_dir": str(self.lab)}), {400: path})


class Looking(Served):
    def test_with_no_session_the_state_asks_the_game_nothing(self):
        status, state, _ = self.call("GET", "/api/state")
        self.assertEqual(status, 200)
        self.assertEqual(self.calls.asked, [])
        self.assertEqual((state["scenes"], state["game"], state["vr"], state["busy"], state["output"], state["checklist"],
                          state["recording"], state["notice"]), (["interior", "slope"], None, None, "", [], None, False, ""))

    def test_while_a_session_is_active_it_shows_what_the_game_says(self):
        write(self.lab / "active.json", {"words": "w", "end": time.time() + 3600, "child": {**LIVE, "run": "20261218-010203"}})
        self.calls.answers[("game", "status")] = {"ok": True, "running": True, "version": 3, "faults": 2, "frames": 9}
        vr = dict(state="eyes", pairs_per_second=43.5, pair_limit_hz=45, why="", eye_width=1792, eye_height=2016)
        self.calls.answers[("game", "vr", "status")] = {"ok": True, **vr}
        card = dict(used_mb=10928, total_mb=16376, busy_percent=92, watts=214.5)
        write(self.lab / "evidence/game/20261218-010203/headset.jsonl", json.dumps({"at": time.time(), "card": card}) + "\n")
        state = self.state()
        self.assertEqual(state["game"], {"running": True, "version": 3, "faults": 2, "why": ""})
        self.assertEqual((state["vr"], state["card"]), (vr, card))
        self.assertEqual(self.calls.asked, [("game", "status", "--pid", str(LIVE["pid"])), ("game", "vr", "status", "--pid", str(LIVE["pid"]))])

    def test_a_game_that_does_not_answer_is_told_plainly_and_vr_is_not_asked(self):
        write(self.lab / "session.json", {"state": "ready", "pid": 5, "owner": {"pid": os.getpid(), "created": machine.process_created(os.getpid())}})
        self.calls.answers[("game", "status")] = {"ok": False, "why": "no game with the development host is running"}
        state = self.state()
        self.assertEqual(state["game"], {"running": False, "version": None, "faults": None,
                                         "why": "no game with the development host is running"})
        self.assertIsNone(state["vr"])
        self.assertEqual(self.calls.asked, [("game", "status")])

    def test_a_session_file_left_by_an_owner_that_is_gone_says_nothing_about_a_game(self):
        write(self.lab / "session.json", {"state": "ready", "pid": 5, "owner": {"pid": 2**31 - 5, "created": 1}})
        self.assertEqual((self.state()["game"], self.calls.asked), (None, []))

    def test_the_game_is_asked_once_in_a_short_while_however_many_pages_look(self):
        write(self.lab / "active.json", {"child": {**LIVE, "run": "20261218-010203"}})
        with mock.patch.object(app, "CACHE", 60):
            self.state(), self.state(), self.state()
        self.assertEqual(self.calls.asked, [("game", "status", "--pid", str(LIVE["pid"])), ("game", "vr", "status", "--pid", str(LIVE["pid"]))])

    def test_it_shows_the_last_lines_of_what_the_open_command_printed(self):
        write(self.lab / "launcher.log", "\n".join(f"line {n}" for n in range(100)))
        self.assertEqual(self.state()["output"], [f"line {n}" for n in range(70, 100)])

    def test_the_checklist_is_the_stored_one_and_then_the_marks_of_the_run_that_is_open(self):
        write(self.lab / "checklist.json", LIST)
        before = self.state()["checklist"]
        self.assertEqual((before["title"], before["live"], [item["mark"] for item in before["items"]]), (LIST["title"], False, [None, None]))
        run = "20261218-010203"
        write(self.lab / "evidence/game" / run / "profile/AppData/Local/ds2vr/checklist.json",
              dict(LIST, items=[dict(ITEMS[0], mark="ok"), ITEMS[1]]))
        write(self.lab / "active.json", {"child": {"pid": 5, "run": run}})
        during = self.state()["checklist"]
        self.assertEqual((during["live"], [item["mark"] for item in during["items"]]), (True, ["ok", None]))

    def test_a_run_name_that_is_not_a_run_is_never_followed(self):
        write(self.lab / "checklist.json", LIST)
        write(self.lab / "elsewhere/profile/AppData/Local/ds2vr/checklist.json", dict(LIST, items=[dict(ITEMS[0], mark="ok"), ITEMS[1]]))
        write(self.lab / "active.json", {"child": {"pid": 5, "run": "../../elsewhere"}})
        marks = [item["mark"] for item in self.state()["checklist"]["items"]]
        self.assertEqual(marks, [None, None])

    def test_a_list_that_is_not_a_list_shows_nothing(self):
        write(self.lab / "checklist.json", "{")
        self.assertIsNone(self.state()["checklist"])


class Opening(Served):
    def test_half_rate_requires_an_explicit_choice_without_generation(self):
        for body in ({"half_rate": 1}, {"ofxr": True, "half_rate": True}):
            self.assertFalse(self.open_at(**body)["ok"])
        self.assertFalse(self.calls.asked)
        self.assertEqual(self.open_at(half_rate=True), {"ok": True})
        self.assertTrue(self.calls.half_rate)

    def test_quality_is_validated_before_any_window_is_requested(self):
        for body in [{"quality": "9999"}, {"quality": []}, {"tracking": 1}, {"tracking": True}]:
            self.assertFalse(self.open_at(**body)["ok"])
        self.assertFalse(self.calls.asked)
        self.assertEqual(self.open_at(quality="balanced"), {"ok": True})
        self.assertEqual(self.calls.display, ("balanced", 0))

    def test_the_confirmed_picture_requires_native_framegen_and_no_external_activation(self):
        for body in ({"picture": 2}, {"own_frames": True, "picture": True}, {"own_frames": True, "picture": 3},
                     {"own_frames": True, "picture": "1"}, {"ofxr": True}, {"flow": 2}, {"tracking": True}):
            self.assertFalse(self.open_at(**body)["ok"])
        self.nothing_ran()
        self.assertEqual(self.open_at(own_frames=True, picture=2), {"ok": True})
        self.assertEqual(self.calls.display, ("standard", 2))

    def open_at(self, **body):
        with mock.patch.object(app, "now", return_value=NOW):
            return self.open(**body)

    def test_a_click_opens_where_the_save_is_with_a_window_of_four_hours_in_his_words(self):
        self.assertEqual(self.open_at(), {"ok": True})
        self.assertEqual(self.calls.asked, [("game", "window", "2026-12-18T18:05:00-03:00",
                                             "Opened by Marco from the launcher at 14:05", "--headset")])
        self.assertEqual(self.calls.started, [("game", "open", "--headset")])

    def test_a_scene_goes_to_the_command_by_name(self):
        self.assertEqual(self.open_at(scene="slope"), {"ok": True})
        self.assertEqual(self.calls.started, [("game", "open", "--headset", "--scene", "slope")])

    def test_recording_with_obs_starts_after_the_window_and_before_the_game(self):
        self.open_at(record=True)
        self.assertEqual(self.events, ["window", "obs", "open"])
        self.assertTrue(self.state()["recording"])

    def test_installed_player_or_other_mod_blocks_development_before_obs(self):
        self.launcher.exe = write(self.root / "game/stand-in.exe", "game")
        proxy = write(self.launcher.exe.with_name("version.dll"), "keep this mod")
        fit = write(self.lab / "fit.json", '{"version":4,"camera_height_cm":2}')
        for recording in (True, False):
            answer = self.open_at(record=recording)
            self.assertFalse(answer["ok"])
            self.assertEqual(answer["why"], self.launcher.refusal())
            self.assertIn("version.dll", answer["why"])
            self.assertIn("Remove", answer["why"])
            self.assertIn("Remover", json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))[answer["why"]])
        self.nothing_ran()
        self.assertEqual(proxy.read_text(), "keep this mod")
        self.assertEqual(fit.read_text(), '{"version":4,"camera_height_cm":2}')

    def test_installation_during_window_request_returns_only_our_window_before_obs(self):
        self.launcher.exe = write(self.root / "game/stand-in.exe", "game")
        ask = self.calls.run

        def granted(*words):
            answer = ask(*words)
            write(self.launcher.exe.with_name("version.dll"), "other installer")
            return answer

        with mock.patch.object(self.calls, "run", side_effect=granted):
            result = self.open_at(record=True)
        self.assertFalse(result["ok"])
        self.assertIn("version.dll", result["why"])
        self.assertEqual((self.events, self.recorder.stops), (["window"], 0))
        self.assertFalse((self.lab / "window.json").exists())
        self.assertEqual(self.launcher.exe.with_name("version.dll").read_text(), "other installer")

    def test_without_the_box_ticked_obs_is_not_asked(self):
        self.open_at()
        self.assertEqual(self.events, ["window", "open"])

    def test_an_obs_that_cannot_record_stops_the_opening_and_gives_the_window_back(self):
        self.recorder.fail = "OBS needs its WebSocket password: put it in local.toml as obs_password"
        answer = self.open_at(record=True)
        self.assertEqual(answer, {"ok": False, "why": self.recorder.fail})
        self.assertEqual((self.events, self.calls.started), (["window", "obs"], []))
        self.assertFalse((self.lab / "window.json").exists())

    def test_a_window_that_is_refused_says_why_and_does_nothing_else(self):
        why = "this release needs game open and the original screen reservation"
        self.calls.answers[("game", "window")] = {"ok": False, "why": why}
        answer = self.open_at(record=True)
        self.assertFalse(answer["ok"])
        self.assertIn(why, answer["why"])
        self.assertEqual((self.events, self.calls.started, self.recorder.stops), (["window"], [], 0))

    def test_a_command_that_cannot_start_gives_everything_back(self):
        self.calls.refuse_start = OSError("no python")
        answer = self.open_at(record=True)
        self.assertFalse(answer["ok"])
        self.assertIn("no python", answer["why"])
        self.assertEqual((self.recorder.stops, (self.lab / "window.json").exists()), (1, False))

    def test_whatever_goes_wrong_after_the_window_gives_everything_back_and_the_page_goes_on(self):
        for error in (ValueError("a reply"), KeyError("requestStatus"), machine.Failed("no"), RuntimeError("odd")):
            with self.subTest(error):
                self.recorder.raises = error
                answer = self.open_at(record=True)
                self.assertFalse(answer["ok"])
                self.assertIn(type(error).__name__, answer["why"])
                self.assertFalse((self.lab / "window.json").exists())
                self.assertEqual(self.state()["busy"], "")
        self.recorder.raises = None
        self.assertEqual(self.open_at(record=True), {"ok": True})

    def test_a_command_that_fails_to_start_in_any_way_stops_the_recording_it_began(self):
        self.calls.refuse_start = machine.Failed("boom")
        answer = self.open_at(record=True)
        self.assertFalse(answer["ok"])
        self.assertIn("boom", answer["why"])
        self.assertEqual((self.recorder.stops, self.recorder.ours, (self.lab / "window.json").exists()), (1, False, False))

    def test_nothing_opens_while_the_open_command_lives(self):
        self.assertTrue(self.open_at()["ok"])
        self.assertIn("still running", self.open_at()["why"])
        self.assertIn("still running", self.state()["busy"])
        self.assertEqual(len(self.calls.started), 1)

    def test_nothing_opens_while_a_session_by_hand_or_a_waiting_window_is_there(self):
        for name in ("active.json", "window.json"):
            write(self.lab / name, {"words": "w", "end": time.time() + 3600})
            with self.subTest(name):
                self.assertFalse(self.open_at()["ok"])
                self.assertTrue(self.state()["busy"])
            (self.lab / name).unlink()
        self.nothing_ran()

    def test_the_session_of_the_bench_does_not_stop_him_since_the_open_command_takes_its_turn_after_it(self):
        me = {"pid": os.getpid(), "created": machine.process_created(os.getpid())}
        write(self.lab / "active.json", {"words": "w", "end": time.time() + 3600, "owner": me, "child": dict(me, run="20261218-000000")})
        self.launcher.exe = write(self.root / "game/stand-in.exe", "game")
        proxy = write(self.launcher.exe.with_name("version.dll"), "bench")
        self.assertFalse(self.open_at(record=True)["ok"])
        self.nothing_ran()
        write(self.lab / "install.json", {"status": "installed", "game_dir": str(proxy.parent),
              "files": [{"name": proxy.name, "sha256": app.saves.digest(proxy)}]})
        self.assertEqual(self.open_at(), {"ok": True})


class Holding(Served):
    """The window a click asks for follows Marco's screen hold, which is read here and never changed."""

    def setUp(self):
        super().setUp()
        self.began = dt.datetime.now(dt.timezone(dt.timedelta(hours=-3))).replace(microsecond=0)
        self.hold = self.lab / "screen"

    def hold_for(self, seconds, owner="MARCO"):
        self.hold.write_text(f"{owner} {int(self.began.timestamp()) + seconds}")

    def window_after(self, **delta):
        return (self.began + dt.timedelta(**delta)).isoformat(timespec="seconds")

    def test_a_hold_that_ends_sooner_than_four_hours_gets_a_window_that_ends_a_minute_before_it(self):
        self.hold_for(3 * 3600)
        with mock.patch.object(app, "now", return_value=self.began):
            self.assertEqual(self.open(), {"ok": True})
        self.assertEqual(self.calls.asked[0][2], self.window_after(hours=3, minutes=-1))

    def test_a_hold_that_ends_later_or_not_at_all_or_is_not_his_changes_nothing(self):
        for content in (f"MARCO {int(self.began.timestamp()) + 5 * 3600}", f"SOMEONE {int(self.began.timestamp()) + 3600}",
                        "unreadable", f"MARCO {int(self.began.timestamp()) - 60}", None):
            with self.subTest(content):
                self.hold.unlink(missing_ok=True)
                if content:
                    self.hold.write_text(content)
                self.assertEqual(app.window_end(self.began, self.hold), self.began + dt.timedelta(hours=4))
        self.assertEqual(app.window_end(self.began, None), self.began + dt.timedelta(hours=4))

    def test_the_hold_is_only_read(self):
        self.hold_for(3 * 3600)
        before = (self.hold.read_bytes(), self.hold.stat().st_mtime_ns)
        with mock.patch.object(app, "now", return_value=self.began):
            self.open()
        self.state()
        self.assertEqual((self.hold.read_bytes(), self.hold.stat().st_mtime_ns), before)

    def test_a_hold_that_is_over_in_a_minute_leaves_no_window_and_opens_nothing(self):
        self.hold_for(45)
        with mock.patch.object(app, "now", return_value=self.began):
            answer = self.open()
        self.assertFalse(answer["ok"])
        self.assertIn("screen hold", answer["why"])
        self.nothing_ran()

    def test_the_page_is_told_plainly_when_less_than_half_an_hour_is_left(self):
        self.assertEqual(self.state()["hold"], "")
        self.hold_for(25 * 60)
        warning = self.state()["hold"]
        self.assertIn("screen hold ends at", warning)
        self.assertIn("in 25 minutes", warning)
        for seconds, owner in ((31 * 60, "MARCO"), (10 * 60, "SOMEONE")):
            self.hold_for(seconds, owner)
            self.assertEqual(self.state()["hold"], "")

    def test_without_a_hold_of_his_it_says_so_plainly_before_asking_for_any_window(self):
        for setup in (self.hold.unlink, lambda: self.hold_for(-60), lambda: self.hold_for(3600, "SOMEONE"),
                      lambda: self.hold.write_text("unreadable")):
            setup()
            with self.subTest(setup):
                answer = self.open()
                self.assertFalse(answer["ok"])
                self.assertIn("opening in the headset needs Marco's screen hold", answer["why"])
                self.assertNotIn("WinError", answer["why"])
                self.nothing_ran()

    def test_without_a_screen_lock_in_local_toml_it_says_where_to_put_it(self):
        answer = app.Launcher(self.lab, self.calls, self.recorder).open(None, False)
        self.assertFalse(answer["ok"])
        self.assertIn("opening in the headset needs Marco's screen hold", answer["why"])
        self.assertIn("screen_lock", answer["why"])
        self.assertIn("local.toml", answer["why"])
        self.nothing_ran()

    def test_the_page_shows_what_it_is_told(self):
        self.assertIn("state.hold", self.call("GET", "/", token=None)[1].decode())


class Leftover(Served):
    """An active.json whose game is gone is told plainly. Nothing here removes it: that is for a person to do."""

    def me(self):
        return {"pid": os.getpid(), "created": machine.process_created(os.getpid())}

    def leave(self, **more):
        write(self.lab / "active.json", {"words": "w", "end": time.time() + 3600} | more)

    def test_a_game_that_is_gone_is_told_plainly_and_nothing_is_cleaned_up(self):
        self.leave(child={"pid": 2**31 - 5, "created": 1, "run": "20261218-010203"})
        busy = self.state()["busy"]
        for word in ("gone", "active.json", "by hand"):
            self.assertIn(word, busy)
        self.assertEqual(self.open(), {"ok": False, "why": busy})
        self.assertTrue((self.lab / "active.json").exists())
        self.nothing_ran()

    def test_an_owner_that_is_gone_or_a_window_that_has_ended_is_told_too(self):
        self.leave(owner={"pid": 2**31 - 5, "created": 1})
        self.assertIn("gone", self.state()["busy"])
        self.leave(end=time.time() - 120)
        self.assertIn("ended", self.state()["busy"])

    def test_a_game_that_lives_is_a_session_that_is_active_and_no_more(self):
        self.leave(child=dict(self.me(), run="20261218-010203"))
        self.assertEqual(self.state()["busy"], "a game session is active")
        self.leave(owner=self.me())
        self.assertEqual(self.state()["busy"], "")


class Marking(Served):
    """A recording the launcher started must not outlive its run, even when the launcher does not live as long."""

    @property
    def marker(self):
        return self.lab / "launcher-recording.json"

    def finish(self):
        self.calls.process.end(0)
        self.launcher.watcher.join(2)

    def test_while_its_recording_goes_on_the_lab_knows_which_open_command_it_is_for(self):
        self.open(record=True)
        found = json.loads(self.marker.read_text())
        self.assertEqual((found["pid"], found["created"]), (os.getpid(), machine.process_created(os.getpid())))

    def test_without_a_recording_of_its_own_there_is_no_marker(self):
        self.open()
        self.finish()
        self.assertFalse(self.marker.exists())

    def test_the_marker_goes_when_the_recording_has_been_stopped_and_stays_while_it_could_not_be(self):
        self.recorder.stop_fail = "OBS keeps recording: stop the recording in OBS"
        self.open(record=True)
        self.finish()
        self.assertTrue(self.marker.exists())
        self.recorder.stop_fail = None
        self.call("POST", "/api/close", {})
        self.launcher.closer.join(2)
        self.assertFalse(self.marker.exists())

    def test_a_launcher_that_starts_and_finds_an_open_command_that_ended_stops_the_recording(self):
        write(self.marker, {"pid": 2**31 - 5, "created": 1, "at": 0})
        self.launcher.recover()
        self.assertEqual((self.recorder.stops, self.recorder.ours, self.marker.exists()), (1, False, False))

    def test_a_marker_whose_recording_cannot_be_stopped_is_kept_and_told(self):
        self.recorder.stop_fail = "OBS keeps recording: stop the recording in OBS"
        write(self.marker, {"pid": 2**31 - 5, "created": 1, "at": 0})
        self.launcher.recover()
        self.assertTrue(self.marker.exists())
        self.assertIn("stop the recording in OBS", self.state()["notice"])

    def test_an_open_command_that_still_runs_is_waited_for_and_its_recording_stopped_at_its_end(self):
        write(self.marker, {"pid": os.getpid(), "created": machine.process_created(os.getpid()), "at": 0})
        game = {"open": True}
        with mock.patch.object(app.machine, "alive", lambda pid, created: game["open"]), mock.patch.object(app, "ADOPT", 0.01):
            self.launcher.recover()
            self.assertEqual(self.recorder.stops, 0)
            self.assertIn("still running", self.state()["busy"])
            game["open"] = False
            self.launcher.watcher.join(2)
        self.assertEqual((self.recorder.stops, self.marker.exists()), (1, False))

    def test_no_marker_or_one_nobody_can_read_is_no_news(self):
        self.launcher.recover()
        write(self.marker, "{")
        self.launcher.recover()
        self.assertEqual(self.recorder.stops, 0)


class Ending(Served):
    def test_close_asks_the_session_to_end_and_the_recording_goes_on_until_the_open_command_has_ended(self):
        self.open(record=True)
        self.assertEqual(self.call("POST", "/api/close", {})[1], {"ok": True})
        self.launcher.closer.join(2)
        self.assertEqual(self.calls.asked[-1], ("game", "close"))
        self.assertTrue(self.recorder.ours)
        self.calls.process.end(0)
        self.launcher.watcher.join(2)
        self.assertEqual((self.recorder.ours, self.recorder.stops), (False, 1))

    def test_close_asks_again_while_the_game_is_not_yet_open(self):
        self.calls.answers[("game", "close")] = [{"ok": False, "why": "no owned session"}] * 2 + [{"ok": True, "requested": "close"}]
        self.open()
        self.call("POST", "/api/close", {})
        self.launcher.closer.join(2)
        self.assertEqual(self.calls.asked.count(("game", "close")), 3)
        self.assertEqual(self.state()["notice"], "")

    def test_a_close_that_is_never_accepted_says_why(self):
        self.calls.answers[("game", "close")] = {"ok": False, "why": "no owned session"}
        self.call("POST", "/api/close", {})
        self.launcher.closer.join(2)
        self.assertEqual(self.calls.asked, [("game", "close")])
        self.assertEqual(self.state()["notice"], "the game was not closed: no owned session")

    def test_a_close_asked_while_the_open_command_lives_gives_up_after_its_patience(self):
        self.calls.answers[("game", "close")] = {"ok": False, "why": "no owned session"}
        self.open()
        self.call("POST", "/api/close", {})
        self.launcher.closer.join(5)
        self.assertGreater(self.calls.asked.count(("game", "close")), 3)
        self.assertIn("no owned session", self.state()["notice"])

    def test_when_the_game_ends_by_itself_the_recording_stops_and_an_unused_window_is_taken_back(self):
        self.calls.consume = False
        self.open(record=True)
        self.assertTrue((self.lab / "window.json").exists())
        self.calls.process.end(1)
        self.launcher.watcher.join(2)
        self.assertEqual((self.recorder.stops, (self.lab / "window.json").exists()), (1, False))

    def test_a_window_of_somebody_else_is_never_taken_back(self):
        self.calls.consume = False
        self.open()
        write(self.lab / "window.json", {"words": "Marco: another window", "end": 1})
        self.calls.process.end(1)
        self.launcher.watcher.join(2)
        self.assertTrue((self.lab / "window.json").exists())

    def test_a_failed_open_command_says_its_reason_and_a_clean_end_says_nothing(self):
        self.calls.consume = False
        self.calls.lines = ["12:00:01 something", "[FAIL] no verified outbound firewall block for the game; nothing opened"]
        self.open()
        self.calls.process.end(1)
        self.launcher.watcher.join(2)
        self.assertEqual(self.state()["notice"], "no verified outbound firewall block for the game; nothing opened")
        self.calls.lines = ["12:00:01 something"]
        self.open()
        self.calls.process.end(2)
        self.launcher.watcher.join(2)
        self.assertEqual(self.state()["notice"], "the open command ended with code 2")
        self.open()
        self.calls.process.end(0)
        self.launcher.watcher.join(2)
        self.assertEqual(self.state()["notice"], "")

    def test_a_recording_that_cannot_be_stopped_is_told_and_stays_ours_for_another_try(self):
        self.recorder.stop_fail = "OBS keeps recording: stop the recording in OBS"
        self.open(record=True)
        self.calls.process.end(0)
        self.launcher.watcher.join(2)
        self.assertIn("stop the recording in OBS", self.state()["notice"])
        self.assertEqual((self.recorder.stops, self.recorder.ours, self.state()["recording"]), (1, True, True))

    def test_a_stop_that_fails_in_a_way_nobody_planned_does_not_kill_the_watch(self):
        self.recorder.stop_raises = ValueError("an answer nobody expected")
        self.open(record=True)
        self.calls.process.end(0)
        self.launcher.watcher.join(2)
        self.assertFalse(self.launcher.watcher.is_alive())
        self.assertIn("ValueError", self.state()["notice"])
        self.assertIn("stop it in OBS", self.state()["notice"])
        self.assertTrue(self.recorder.ours)

    def test_close_tries_again_to_stop_a_recording_that_could_not_be_stopped(self):
        self.recorder.stop_fail = "OBS keeps recording: stop the recording in OBS"
        self.open(record=True)
        self.calls.process.end(0)
        self.launcher.watcher.join(2)
        self.recorder.stop_fail = None
        self.call("POST", "/api/close", {})
        self.launcher.closer.join(2)
        self.assertEqual((self.recorder.ours, self.recorder.stops, self.state()["notice"]), (False, 2, ""))


if __name__ == "__main__":
    unittest.main()
