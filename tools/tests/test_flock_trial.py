"""tools/flock_trial.py and card_memory.py over stand-ins: the filling stops at the pace that fell, and is always given back."""
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import card_memory
import card_window
import flock_trial
import stage as stages
from fake_player import Player


class Filling(unittest.TestCase):
    def fill(self, falls_at, used=12000):
        game, started = Player(), []
        flock = flock_trial.Flock(game.stage)

        def begin(words, **_):
            started.append(mock.Mock(words=words))
            return started[-1]

        def part(name, seconds):
            if falls_at == "breaks":
                raise stages.Broken("the game stopped answering")
            return 8 if len(flock.fillers) >= falls_at else 30

        flock.part = mock.Mock(side_effect=part)
        board = mock.Mock(read=lambda: {"used_mb": used + 512 * len(started)})
        with mock.patch.object(flock_trial.subprocess, "Popen", begin), mock.patch.object(flock_trial.gpu_meter, "meter", board):
            try:
                self.pace = flock.fill("filler.exe")
            except stages.Broken:
                pass
        return flock, started

    def test_it_stops_at_the_step_that_took_the_pace_and_all_of_it_can_be_given_back(self):
        flock, started = self.fill(3)
        self.assertEqual([one.words for one in started], [["filler.exe", "512", "540"]] * 3)
        self.assertEqual([call.args[0] for call in flock.part.call_args_list], ["filled 512", "filled 1024", "filled 1536", "as full as his"])
        self.assertEqual(self.pace, 8)
        flock.empty()
        self.assertTrue(all(one.kill.called for one in started))

    def test_it_never_fills_the_card_beyond_what_the_headset_session_had_in_use(self):
        self.assertEqual(len(self.fill(99, used=13300)[1]), 3)  # 13,300 and three of them are 14,836
        self.assertEqual(len(self.fill(99, used=14600)[1]), 0)
        self.assertIsNone(self.pace)

    def test_it_stops_when_windows_gives_the_filler_no_more_of_the_board(self):
        game = Player()
        flock = flock_trial.Flock(game.stage)
        flock.part = mock.Mock(return_value=30)
        with mock.patch.object(flock_trial.subprocess, "Popen"), \
             mock.patch.object(flock_trial.gpu_meter, "meter", mock.Mock(read=mock.Mock(side_effect=[{"used_mb": used} for used in (12700, 13220, 13230)]))):
            flock.fill("filler.exe")
        self.assertEqual(len(flock.fillers), 2)

    def test_a_game_that_dies_in_a_trial_leaves_no_filler_behind(self):
        started, game = [], Player()
        with mock.patch.dict(flock_trial.os.environ, {"DS2VR_TRIAL_FILL": "filler.exe", "DS2VR_TRIAL_FULL": "first"}), \
             mock.patch.object(flock_trial.subprocess, "Popen", lambda words, **_: started.append(mock.Mock()) or started[-1]), \
             mock.patch.object(flock_trial.gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": 12000})), \
             mock.patch.object(flock_trial.Flock, "part", side_effect=stages.Broken("the game stopped answering")):
            with self.assertRaises(stages.Broken):
                flock_trial.run(game.stage)
        self.assertEqual([one.kill.called for one in started], [True])


class Visit(unittest.TestCase):
    def visit(self, root, fails=None):
        saved = root / "run/profile/Documents/GAME/765"
        saved.mkdir(parents=True)
        for number, age in ((3, 100), (23, 900), (7, 500)):
            (saved / f"manualsave{number}.dat").write_bytes(b"old %d" % number)
            os.utime(saved / f"manualsave{number}.dat", ns=(age * 10**9, age * 10**9))
        (root / "session.dat").write_bytes(b"where it was slow")
        game, seen = Player(), []
        game.stage.folder = root / "run/trials/001-flockride"

        def switch(scene, copy, *_):
            seen.append((scene.files[0].path, (copy / scene.files[0].path).read_bytes()))
            if fails:
                raise fails

        with mock.patch.object(flock_trial.scenes, "switch", switch), mock.patch.object(game.stage, "until"):
            try:
                flock_trial.Flock(game.stage).visit(root / "session.dat")
            except stages.Broken:
                pass
        newest = saved / "manualsave23.dat"
        return seen, newest.read_bytes(), newest.stat().st_mtime_ns // 10**9, sorted(path.name for path in saved.iterdir())

    def test_the_save_takes_the_place_of_the_newest_one_for_a_moment(self):
        for fails in (None, stages.Broken("the menu is not the one expected")):
            with tempfile.TemporaryDirectory() as root:
                seen, bytes_after, age, names = self.visit(Path(root), fails)
            self.assertEqual(seen, [("765/manualsave23.dat", b"where it was slow")])
            self.assertEqual((bytes_after, age, names), (b"old 23", 900, ["manualsave23.dat", "manualsave3.dat", "manualsave7.dat"]))


class Moves(unittest.TestCase):
    def order(self, **environment):
        game, done = Player(), []
        said = lambda name: lambda self, *_: done.append(name) or 30
        with mock.patch.dict(flock_trial.os.environ, environment), \
             mock.patch.multiple(flock_trial.Flock, **{name: said(name) for name in ("part", "moves", "drive", "visit", "ride", "reduced", "survey", "card", "larger", "flat")}):
            flock_trial.run(game.stage)
        return done

    def test_from_the_scene_itself_his_moves_begin_at_once(self):
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="cloud.jsonl")[0], "moves")
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="a.jsonl", DS2VR_TRIAL_SAVE="a.dat")[:2], ["visit", "part"])
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="steer.jsonl", DS2VR_TRIAL_BIKE="1")[0], "drive")

    def test_particle_checks_are_only_sampled_on_request_at_each_pose(self):
        with mock.patch.dict(flock_trial.os.environ, {}, clear=True):
            self.assertNotIn("survey", self.order())
            self.assertEqual(self.order(DS2VR_TRIAL_SURVEY="1")[2:], ["part", "survey"] * 3)
            self.assertEqual(self.order(DS2VR_TRIAL_SURVEY="1", DS2VR_TRIAL_TECH29="1")[2:], ["part", "reduced", "survey"] * 3)
            self.assertEqual(self.order(DS2VR_TRIAL_CARD="1", DS2VR_TRIAL_TECH29="1")[2:], ["part", "card", "reduced"] * 3)

    def test_the_first_pass_keeps_the_players_settings_and_effects_even_when_slow(self):
        game, seen = Player(), []
        game.stage.head.side_effect = lambda **pose: seen.append((pose.get("yaw"), pose.get("pitch")))
        with mock.patch.dict(flock_trial.os.environ, {}, clear=True), \
             mock.patch.object(flock_trial.Flock, "part", return_value=8) as part, \
             mock.patch.object(flock_trial.Flock, "hunt") as hunt:
            flock_trial.run(game.stage)
        self.assertEqual(seen, [(0, 10), (90, 10), (0, 10)])
        self.assertEqual([call.args[0] for call in part.call_args_list], ["start", "ride", "ahead", "aside", "back"])
        self.assertEqual([call.args[0] for call in game.stage.look.call_args_list], ["ahead", "aside", "back"])
        self.assertFalse(game.stage.ask.called)
        self.assertFalse(game.stage.burst.called or hunt.called)
        game.stage.neutral.assert_called_once()

    def test_replayed_moves_and_the_look_back_use_the_same_fixed_scale(self):
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="a.jsonl"), ["moves", "part", "part", "part"])

    def test_measurement_boundaries_preserve_the_export_clock_and_release_controls_on_failure(self):
        for fail in (False, True):
            stage, clock, sent = Player().stage, [0], []
            stage.clock = lambda: clock[0]
            stage.pause.side_effect = lambda seconds: clock.__setitem__(0, clock[0] + seconds)
            stage.sim.side_effect = stage.sim_sample.side_effect = lambda *lines: sent.append((clock[0], lines))
            steps = [(t, ["head pose " + str(i)]) for i, t in enumerate((1.0, 1.5, 3.0, 3.3, 5.1))]
            flock = flock_trial.Flock(stage)
            flock.now = lambda: (clock[0], {}, 0)

            def record(*_):
                if fail:
                    raise stages.Broken("no status")
                clock[0] += .12
                return flock.now()

            flock.row = record
            with mock.patch.object(flock_trial.motion_log, "exported", return_value=steps):
                if fail:
                    with self.assertRaises(stages.Broken):
                        flock.moves("route")
                else:
                    flock.moves("route")
                    self.assertEqual([round(t, 2) for t, _ in sent[:-1]], [0, .5, 2, 2.3, 4.1])
            self.assertEqual(sent[-1][1], ("input clear",))

    def test_on_the_motorcycle_the_steering_begins_only_in_its_saddle(self):
        game, done = Player(), []
        game.stage.context["scene"] = "flock"
        flock = flock_trial.Flock(game.stage)
        with mock.patch.object(flock_trial.Bike, "mount", lambda bike: done.append(("mount", bike.scene))), \
             mock.patch.object(flock, "moves", lambda path: done.append(("steer", path))):
            flock.drive("steer.jsonl")
        self.assertEqual(done, [("mount", "flock"), ("steer", "steer.jsonl")])

    def test_the_walk_uses_a_live_path_after_measuring_the_neutral_height(self):
        stage = mock.Mock(context={"scene": "flock"}, pid=0)
        events = []

        def measure():
            stage.ask("path", "start")
            stage.ask("path", "stop")
            return 1.7

        def mount(bike):
            self.assertEqual(events[-1], "start", "a stopped path repeats the same position on every step")
            raise stages.Unknown("the motorcycle is not here")

        stage.neutral_height.side_effect = measure
        stage.ask.side_effect = lambda command, word: events.append(word)
        flock = flock_trial.Flock(stage)
        with mock.patch.object(flock_trial.Bike, "mount", mount), self.assertRaises(stages.Unknown):
            flock.drive("unreached")
        self.assertEqual(events, ["start", "stop", "start", "stop"])


class Portion(unittest.TestCase):
    def test_gpu_camera_numbers_are_not_shared_across_game_or_headset_restarts(self):
        for last, generation in ((2, 1), (4, 2)):
            a = self.sample(0, 3, pair_path={"xr_session_generation": 1})
            b = self.sample(.5, last, pair_path={"xr_session_generation": generation})
            a[1]["pair_load"]["draw_qpc"] = [101, 102, 103]
            b[1]["pair_load"]["draw_qpc"] = [101, 102, 103, 104][:last]
            self.assertEqual(card_window.by_camera([a, b]), {})
        self.assertEqual(set(card_window.by_camera([a])), {101, 102, 103})

    def test_gpu_report_waits_for_the_control_window_and_keeps_only_exact_camera_matches(self):
        stage = Player().stage
        flock = flock_trial.Flock(stage)
        times = dict(run=71, valid=3, issued=3, pending=0, missed=0, invalid=0)
        game = dict(**times, slowest=[dict(draw_qpc=102), dict(draw_qpc=103), dict(draw_qpc=555)])
        eyes = dict(**times, slowest=[dict(draw_qpc=102, generated=True)])
        calls = []
        def ask(*words):
            calls.append(words)
            if words[-1] == "start":
                return dict(ok=True, run=71, capturing=True)
            if words[-1] == "stop":
                return dict(ok=True, run=71, capturing=False)
            return dict(ok=True, run=71, capturing=False, game=game, eyes=eyes)
        def part(name, seconds, *, settled=False):
            calls.append((name, seconds, settled))
            samples = [self.sample(0, 1), self.sample(.2, 3), self.sample(.4, 5)]
            samples[1][1]["pair_load"]["draw_qpc"] = [0, 102, 103]
            samples[2][1]["pair_load"]["draw_qpc"] = [0, 102, 103, 103, 105]
            flock.samples = samples
            flock.parts.append(dict(part=name, **flock_trial.portion(samples)))
            return 10
        stage.ask.side_effect = ask
        flock.part = part
        self.assertEqual(flock.card("ahead", part("ahead", 8)), 10)
        self.assertEqual(calls[1:], [("time", "card", "start"), ("ahead GPU", 7, True), ("time", "card", "stop"),
                                     ("ahead GPU off", 8, False), ("time", "card")])
        out = stage.note.call_args.kwargs["card ahead"]
        self.assertEqual(out["interruptions"], [])
        self.assertEqual([r["source_pair"] for r in out["gpu"]["game"]["slowest"]], [2, None, None])
        self.assertEqual(out["gpu"]["eyes"]["slowest"][0]["source_pair"], 2)

    def test_a_gpu_window_never_takes_over_another_trial_and_stops_on_an_interruption(self):
        stage = Player().stage
        stage.ask.side_effect = [dict(ok=False, why="busy"), dict(ok=True, run=9, capturing=True), dict(ok=True, run=9, capturing=False)]
        flock = flock_trial.Flock(stage)
        flock.part = mock.Mock(side_effect=stages.Broken("interrupted"))
        self.assertEqual(flock.card("ahead", 12), 12)
        stage.ask.assert_called_once_with("time", "card", "start")
        with self.assertRaises(stages.Broken):
            flock.card("back", 12)
        self.assertEqual(stage.ask.call_args_list[-1], mock.call("time", "card", "stop"))

    def test_a_stale_or_incomplete_gpu_measurement_never_passes_as_a_fresh_one(self):
        for key, value, reason in (("run", 1, "game window changed"), ("pending", 2, "game incomplete"),
                                  ("valid", 0, "game unavailable"), ("invalid", 1, "game incomplete"), ("missed", 1, "game incomplete")):
            times = dict(run=2, issued=10, valid=10, missed=0, invalid=0, pending=0, slowest=[])
            stage = Player().stage
            stage.ask.side_effect = [dict(ok=True, run=2, capturing=True), dict(ok=True, run=2, capturing=False),
                                     dict(ok=True, run=2, capturing=False, game=times | {key: value}, eyes=times)]
            flock = flock_trial.Flock(stage)
            flock.part = mock.Mock(side_effect=[10, 11])
            flock.card("back", 10)
            out = stage.note.call_args.kwargs["card back"]
            self.assertIn(reason, out["interruptions"])
            if key == "run":
                self.assertNotIn("game", out["gpu"])

    def test_profile_change_only_between_clean_windows_invalidates_the_comparison(self):
        for probe in ("reduced", "survey"):
            for switched in (False, True):
                stage = Player().stage
                stage.ask.side_effect = [{"ok": True, "armed": True, "survey": True}, {"ok": True, "calls": 2500}]
                flock = flock_trial.Flock(stage)
                def part(name, seconds, **_):
                    form = "balanced" if switched and len(flock.parts) == 1 else "performance"
                    data = flock_trial.portion([self.sample(0, 1, picture_form=form), self.sample(.3, 4, picture_form=form)])
                    flock.parts.append(dict(part=name, **data))
                    return data["pairs_hz"]
                flock.part = part
                getattr(flock, probe)("ahead", part("ahead", 8))
                data = stage.note.call_args.kwargs[f"{probe} ahead"]
                self.assertEqual(data["interruptions"], ["picture_form"] if switched else [])
                self.assertEqual(data["during"], 10)  # still keep the observed rate

    def test_particle_counts_have_controls_and_keep_every_effect(self):
        stage = Player().stage
        stage.ask.side_effect = [{"ok": True, "survey": True}, {"ok": True, "calls": 5000, "two_cameras": 4100}]
        flock = flock_trial.Flock(stage)
        flock.part = mock.Mock(side_effect=[8, 9])
        flock.survey("ahead", 10)
        self.assertEqual(stage.ask.call_args_list, [mock.call("effects", "survey"), mock.call("effects", "stop")])
        data = stage.note.call_args.kwargs["survey ahead"]
        self.assertEqual([data["before"], data["during"], data["after"]], [10, 8, 9])
        self.assertEqual(data["jobs"]["two_cameras"], 4100)
        self.assertFalse(stage.head.called)

    def test_the_survey_stops_on_failure_but_never_takes_over_a_busy_filter(self):
        stage = Player().stage
        stage.ask.side_effect = [{"ok": False, "why": "busy"}, {"ok": True, "survey": True}, {"ok": True}]
        flock = flock_trial.Flock(stage)
        flock.part = mock.Mock(side_effect=stages.Broken("interrupted"))
        flock.survey("aside", 29)
        flock.part.assert_not_called()
        stage.ask.assert_called_once_with("effects", "survey")
        with self.assertRaises(stages.Broken):
            flock.survey("back", 10)
        self.assertEqual(stage.ask.call_args_list[-1], mock.call("effects", "stop"))

    def test_a_live_probe_observes_the_first_second_of_its_stable_window_too(self):
        flock = flock_trial.Flock(Player().stage)
        flock.now = mock.Mock(return_value=self.sample(0, 1))
        flock.row = mock.Mock(side_effect=[self.sample(1, 2), self.sample(2, 3)])
        self.assertEqual(flock.part("probe", 2, settled=True), 1)
        self.assertEqual(flock.parts[-1]["seconds"], 2)
        self.assertEqual(flock.parts[-1]["counts"]["pairs"], 2)

    def test_timed_draws_have_an_uninstrumented_return_at_the_same_pose(self):
        stage = Player().stage
        stage.ask.side_effect = lambda *args: {"ok": True, "armed": args[-1] != "stop", "calls": 25, "draw_jobs": {"view_0": {"completed": 25}}}
        flock = flock_trial.Flock(stage)
        flock.part = mock.Mock(side_effect=[7, 10])
        flock.reduced("ahead", 11)
        self.assertEqual(stage.ask.call_args_list, [mock.call("tech29", "start"), mock.call("tech29", "stop")])
        data = stage.note.call_args.kwargs["reduced ahead"]
        self.assertEqual([data["before"], data["during"], data["after"]], [11, 7, 10])
        self.assertEqual(data["draws"]["calls"], 25)
        self.assertFalse(stage.head.called)

    def test_a_failure_or_an_unavailable_game_hook_cannot_leave_a_probe_behind(self):
        for available in (False, True):
            stage = Player().stage
            stage.ask.side_effect = lambda *args: {"ok": available, "armed": available}
            flock = flock_trial.Flock(stage)
            flock.part = mock.Mock(side_effect=stages.Broken("cut short"))
            if available:
                with self.assertRaises(stages.Broken):
                    flock.reduced("aside", 30)
            else:
                flock.reduced("aside", 30)
                self.assertFalse(flock.part.called)
            self.assertEqual(stage.ask.call_args_list[-1], mock.call("tech29", "stop"))

    def sample(self, elapsed, counter, **changes):
        steps = [0, 33333, 33333, 170000, 33333][:counter]
        load = dict(pairs=counter, camera_cpu_us=counter * 18000, present_to_camera_us=counter * 9500,
                    last_pair=counter, last_pairs=[[us, 12000, 23000, 66000] for us in steps])
        status = dict(state="eyes", on=True, display_period_ns=11111111, pair_limit_hz=30, picture_form="performance",
                      eye_percent=80, eye_width=1440, eye_height=1616, views_sent=1, one_eye_why="near",
                      pairs=counter, frames=3 * counter, frames_repeated=counter, own_made=counter,
                      one_eye_single=counter, one_eye_both=0, pair_load=load)
        return elapsed, status | changes, counter * 2

    def test_a_window_uses_only_its_own_pairs_and_separates_the_clocks(self):
        data = flock_trial.portion([self.sample(0, 2), self.sample(.2, 4), self.sample(.3, 5)])
        self.assertEqual(data["interruptions"], [])
        self.assertEqual(data["pairs_hz"], 10)
        self.assertEqual(data["game_hz"], 20)
        self.assertEqual(data["counts"]["frames"], 9)
        self.assertEqual(data["counts"]["frames_repeated"], 3)
        self.assertEqual(data["counts"]["own_made"], 3)
        self.assertEqual(data["counts"]["one_eye_single"], 3)
        self.assertEqual(data["camera_cpu_ms"], 18)
        self.assertEqual(data["present_to_camera_ms"], 9.5)
        self.assertEqual(data["arrivals"]["pairs"], 3)
        self.assertEqual(data["arrivals"]["first_shown_ms"]["max"], 170)
        self.assertEqual(data["arrivals"]["pace"][0]["late"], 1)
        self.assertEqual(data["settings"]["eye_height"], 1616)

    def test_screen_restart_and_changes_inside_a_window_cannot_give_a_comparable_rate(self):
        for change in (dict(state="screen"), dict(pairs=1), dict(pair_limit_hz=24), dict(eye_percent=70),
                       dict(display_period_ns=0), dict(frames=0), dict(picture_form="whole")):
            data = flock_trial.portion([self.sample(0, 2), self.sample(.2, 4, **change), self.sample(.3, 5)])
            self.assertTrue(data["interruptions"], change)
            self.assertIsNone(data["pairs_hz"])

    def test_the_number_of_real_views_can_change_without_a_settings_change(self):
        data = flock_trial.portion([self.sample(0, 2), self.sample(.2, 4, views_sent=2, one_eye_why="both", one_eye_both=2)])
        self.assertEqual(data["counts"]["one_eye_both"], 2)
        self.assertEqual(data["interruptions"], [])
        self.assertIsNone(data["counts"]["one_eye_made"])


class Hunt(unittest.TestCase):
    def hunt(self, guilty, fast=30, overrides=None, switched=None):
        game, out = Player(), set()
        flock = flock_trial.Flock(game.stage)
        running = [f"effect{i}" for i in range(11)]

        def ask(*words, **_):
            if words[:2] == ("effects", "off"):
                out.add(words[2])
            elif words[0] == "effects" and len(words) == 2:
                out.clear()
            return {"effects": [[name, 9, 0] for name in running]}

        game.stage.ask.side_effect = ask
        def part(name, seconds):
            settings = dict(picture_form="balanced" if name == switched else "performance", display_period_ns=11111111)
            pace = (overrides or {}).get(name, fast if guilty in out else 8)
            flock.parts.append(dict(part=name, settings=settings, pairs_hz=pace, interruptions=[]))
            return pace
        flock.part = part
        flock.hunt()
        self.assertFalse(out)
        self.assertEqual(game.stage.ask.call_args.args, ("effects", "stop"))
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_only_a_repeatable_change_with_both_returns_qualifies_as_a_candidate(self):
        for guilty in ("effect0", "effect5", "effect10"):
            said = self.hunt(guilty)
            self.assertEqual((said["candidate"], said["paces"]), (guilty, [30, 8, 30, 8]))
            self.assertNotIn("culprit", said)

    def test_switching_profile_between_windows_cannot_name_an_effect(self):
        for switched in ("logging only", "one out", "after logging"):
            data = self.hunt("effect5", switched=switched)
            self.assertIsNone(data["candidate"])
            self.assertIn("picture_form", data["logger_interruptions"])

    def test_a_real_difference_can_be_below_22_and_a_small_one_is_inconclusive(self):
        self.assertEqual(self.hunt("effect4", 17)["candidate"], "effect4")
        self.assertIsNone(self.hunt("effect4", 8.8)["candidate"])
        self.assertIsNone(self.hunt("something else")["candidate"])

    def test_the_observer_or_a_departing_flock_cannot_be_mistaken_for_one_effect(self):
        for change in ({"before logging": 26}, {"all in": 29}, {"one out again": 8},
                       {"restored": 30}, {"after logging": 28}, {"all in": None}):
            self.assertIsNone(self.hunt("effect4", overrides=change)["candidate"], change)

    def test_an_interrupted_measurement_always_stops_the_effect_logger(self):
        game = Player()
        flock = flock_trial.Flock(game.stage)
        flock.part = mock.Mock(side_effect=[8, stages.Broken("interrupted")])
        with self.assertRaises(stages.Broken):
            flock.hunt()
        self.assertEqual(game.stage.ask.call_args.args, ("effects", "stop"))


class Options(unittest.TestCase):
    PLACES = {"service": 0x100, "block": 0x8, "apply": 0x200, "most": 16, "options": [["Shadows", 0, 4, 1], ["Haze", 4, 4, 0], ["Glass", 8, 1, 0]]}

    def lower(self, memory, guilty=None):
        game, written = Player(), []
        flock = flock_trial.Flock(game.stage)

        def ask(verb, address, *rest, **_):
            if verb == "write":
                written.append(int(address, 16))
                memory[int(address, 16)] = int(rest[0])
            return {"ok": True, "value": memory[int(address, 16)]}

        game.stage.ask.side_effect = ask
        flock.part = lambda name, seconds: 30 if guilty and memory[guilty] == 0 else 8
        flock.options(self.PLACES, 0x1000)
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}, written

    def test_the_option_that_brings_the_pace_back_is_named_and_all_get_their_value_back(self):
        memory = {0x1100: 0x5000, 0x5008: 4, 0x500C: 3, 0x5010: 1, 0x1200: 0}
        said, _ = self.lower(memory, 0x500C)
        self.assertEqual(said["option_paces"], {"Shadows": 8, "Haze": 30, "Glass": 8, "all": 30})
        self.assertEqual([memory[at] for at in (0x5008, 0x500C, 0x5010)], [4, 3, 1])
        self.assertEqual(said["options_back"], 8)

    def test_a_block_that_does_not_look_like_options_is_left_alone(self):
        said, written = self.lower({0x1100: 0x5000, 0x5008: 4, 0x500C: 70000, 0x5010: 1, 0x1200: 0})
        self.assertEqual((written, "options_refused" in said), ([], True))


class Memory(unittest.TestCase):
    def test_the_answer_of_windows_is_read_at_its_places(self):
        reader = card_memory.Reader(0)
        self.assertIsNone(reader.board)
        reader.board, reader.nvml = b"card", None
        mb = card_memory.MB
        group = struct.pack("<8Q", 15277 * mb, 13000 * mb, 12000 * mb, 0, 0, 600 * mb, 400 * mb, 0).ljust(776, b"\0")
        mine = (b"\0" * 40 + struct.pack("<Q", 8139 * mb)).ljust(776, b"\0")
        whole = (struct.pack("<2I", 3, 2).ljust(432, b"\0") + struct.pack("<8Q", 9 * mb, 9 * mb, 9 * mb, 9 * mb, mb, 2 * mb, 3 * mb, 4 * mb)).ljust(776, b"\0")
        ran = [70_000_000, 0]  # in steps of 100 ns
        reader._ask = lambda kind, luid, which=0: struct.pack("<Q", ran[which]) if kind == 6 else {9: group, 2: mine, 0: whole}[kind]
        with mock.patch.object(card_memory.time, "perf_counter", side_effect=[10, 12]):
            self.assertEqual(reader.read(), dict(budget=15277, wanted=13000, held=12000, pushed=1000, evicted=8139, moved=10, engines={}))
            ran[:] = 85_000_000, 10_000
            self.assertEqual(reader.read()["engines"], {"0": 75.0})  # what the second engine did is under a tenth of a percent

    def test_the_log_keeps_one_reader_for_each_process(self):
        with mock.patch.object(card_memory, "_kept", None), mock.patch.object(card_memory, "Reader", side_effect=lambda pid: mock.Mock(pid=pid)) as made:
            for pid in (7, 7, 8):
                card_memory.of(pid)
            self.assertEqual([call.args for call in made.call_args_list], [(7,), (8,)])
            card_memory._kept.read.side_effect = OSError("the process is gone")
            self.assertEqual(card_memory.of(8), {})


if __name__ == "__main__":
    unittest.main()
