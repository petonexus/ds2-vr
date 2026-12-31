import contextlib
import io
import json
import shutil
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import fake_bench
from fake_actions import ActionPlayer
from fake_air import BoomerangPlayer, CatchPlayer
from fake_ammo import AmmoPartPlayer, AmmoPlayer, BarrelPlayer, EmptyPlayer, ForeEndPlayer, HeavyPlayer, HeldPlayer, MaserPlayer, ReloadGatePlayer, ScopePlayer
from fake_armed import ArmedEdgePlayer, GunJumpPlayer, LastGrenadePlayer
from fake_care import CarePlayer
from fake_crate import CrateBlowPlayer
from fake_drink import DrinkPlayer
from fake_edge import EdgePlayer, LandingPlayer
from fake_own_magazine import MagazinePlayer, ModelPlayer
from fake_body_fit import BodyFitPlayer
from fake_board_strip import BoardJumpPlayer, BoardStripPlayer
from fake_news import FaintPlayer, MortalPlayer, NewsPlayer
from fake_board_return import BoardButtonPlayer, BoardReturnPlayer
from fake_cargo_flight import CargoFlightPlayer
from fake_cargo_grips import CargoBodyPlayer, CargoGripPlayer, CargoListPlayer
from fake_ear import EarPlayer
from fake_stand import StandPlayer
from test_first_stereo_trial import FirstStereo
from fake_clarity import ClarityPlayer
from fake_extent import ExtentPlayer
from fake_foe import FoePlayer
from fake_equipment_catalog import EquipmentCatalogPlayer
from fake_glance import GlancePlayer
from fake_gloves import GlovesPlayer
from fake_holster import HolsterPlayer
from fake_grenade import GrenadePlayer
from fake_bike import BikePlayer
from fake_ladder_length import LengthPlayer
from fake_leaves import LeafPlayer
from fake_human import (BreathPlayer, BreathWalkPlayer, CratePlayer, DriverPlayer, GlovePlayer, FlingPlayer, LowPlayer, PunchPlayer, QuickPunchPlayer, RaisedArmsPlayer, RiderPlayer,
                        RiflePlayer, RunnerPlayer, RunPunchPlayer, ShoulderPlayer, ThrowerPlayer, WatchPlayer)
from fake_melee import MeleePlayer
from fake_menus import MenusPlayer
from fake_eye_proof import EyeProofPlayer
from fake_gates import GatePlayer
from fake_map import MapPlayer, TipPlayer
from fake_menu import MenuPlayer
from fake_wheel import LadderFromWheel, WheelPlayer
from fake_native_control import GuardImpactPlayer, NativeControlPlayer
from fake_card import CardPlayer, RankPlayer
from fake_offers import DoorPlayer, GatherPlayer, TerminalPlayer
from fake_one_eye import BesidePlayer, ChangePlayer, FormsPlayer, FullCardPlayer, OneEyePlayer, OpeningPlayer, OneEyeSharePlayer, ReliefPlayer, StripPlayer, WeighedPlayer
from fake_hand_stop import FIST_AT, StopPlayer, his
from fake_hand_turn import TurningHand
from fake_pack import PackPlayer
from fake_signs import SignsPlayer
from fake_player import HalfRatePlayer, Player
from fake_prompt import PromptPlayer
from fake_pulses import BlowPlayer, NoticePlayer
from fake_recording import RecordingPlayer
from fake_scene_pair import ScenePlayer
from fake_versus import HandPlayer, HeadPlayer, VersusPlayer
from fake_placement import PlacementPlayer, RopePlayer, WaterPlayer
from fake_both_hands import BothHandsPlayer
from fake_prompts import PromptsPlayer
from fake_perf import PerfPlayer, SmoothTurnPlayer
from fake_rider_body import CarrierPlayer, GearPlayer, SwayPlayer
from fake_figures import FiguresPlayer
from fake_ideas import IdeasPlayer
from fake_return import ReturnPlayer
from fake_room import RoomPlayer
from fake_scene_live import FilmPlayer
from fake_sensor import SensorPlayer
from fake_sign_list import SignPlayer
from fake_store import StorePlayer
from fake_strap_pull import StrapPullPlayer
from fake_lean import LeanPlayer
from fake_arms import SpreadPlayer
from fake_truck import TruckPlayer
from fake_strike import ButtonPlayer, ComboPunchPlayer, LentPunchPlayer, StillPlayer, StrikePlayer
from fake_watch import ArrowPlayer, PullPlayer, TouchPlayer
from fake_vehicle import BedPlayer, RideCasePlayer
from fake_world import WORLD
from fake_wrist_locale import LocalePlayer
from fake_wrist_plans import RehearsalPlayer
import game
import machine
import scenes
import session
import stage as stages
import trial
from commands import game as command

JUDGE = '''import json, sys
name = sys.argv[2].replace("\\\\", "/").rsplit("/", 1)[-1]
if "bad" in name:
    print(json.dumps({"verdict": "failed", "why": "the same picture in both eyes", "metrics": {}})); sys.exit(1)
if "blur" in name:
    print(json.dumps({"verdict": "unknown", "why": "too dark to match", "metrics": {}})); sys.exit(2)
print(json.dumps({"verdict": "passed", "why": "depth", "metrics": {"words": len(sys.argv) - 1}})); sys.exit(0)
'''


class Try(unittest.TestCase):
    """`game try` from the outside, on a fake game and a fake simulator, with the compiler and the session owner replaced."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)
        self.lab, self.run_dir, self.trials = self.dir / "lab", self.dir / "run", self.dir / "trials"
        for path in (self.lab, self.run_dir, self.trials):
            path.mkdir()
        self.dll = self.dir / "mod.dll"
        self.dll.write_bytes(b"mod")
        (self.dir / "judge.py").write_text(JUDGE)
        self.judge = [sys.executable, "-E", str(self.dir / "judge.py")]
        self.game = fake_bench.Game(self.dll)
        self.sim = fake_bench.Sim(self.run_dir, self.game.pid)
        self.sim.start()
        self.addCleanup(self.end_simulator)
        self.session = SimpleNamespace(pid=self.game.pid, created=1, run=self.run_dir, scene="fixture")
        self.opened = []
        self.used = mock.Mock()
        self.compiled = (self.dll, self.judge)
        for patch in (mock.patch.object(game, "ask", self.game.ask),
                      mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}),
                      mock.patch.object(command, "compile_mod", lambda: self.compiled),
                      mock.patch.object(command, "open_session", self.open_session),
                      mock.patch.object(command, "touch_session", self.used),
                      mock.patch.object(stages.Stage, "sim_patience", 2),  # it answers from a thread: a computer that compiles beside it can hold that up
                      mock.patch.object(stages.Stage, "picture_patience", 1)):
            patch.start()
            self.addCleanup(patch.stop)

    def end_simulator(self):
        self.sim.stop.set()
        self.sim.join(5)

    def open_session(self, settings, scene, fresh=False):
        self.opened.append((scene, fresh))
        return self.session

    def script(self, name, body):
        (self.trials / f"{name}.py").write_text("def trial(stage):\n    '''Proves something.'''\n" + textwrap.indent(textwrap.dedent(body), "    "))

    def attempt(self, name, **options):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = command.attempt(name, trials=self.trials, **options)
        lines = out.getvalue().splitlines()
        self.assertEqual(len(lines), 1, f"stdout is the one line of JSON, and nothing else: {out.getvalue()!r}")
        return code, json.loads(lines[0]), err.getvalue()

    def left_neutral(self):
        self.assertFalse(self.game.on, "VR is off")
        self.assertEqual(self.game.values, {"eyes.separation": 1}, "values are as the job left them")
        self.assertFalse(list((self.lab / "turn").glob("*.ticket")), "the turn is given back")


class Outcomes(Try):
    def test_opt_in_burst_keeps_pairs_and_metadata_alongside_the_normal_smoke_verdict(self):
        self.script("smoke", 'stage.look("eyes")')
        code, row, _ = self.attempt("smoke", burst=True)
        self.assertEqual(code, 0, row)
        self.assertEqual(row["looks"], {"eyes": "passed"})
        self.assertEqual(row["context"]["burst_frames"], 12)
        folder = Path(row["evidence"])
        for suffix in ("_left.png", "_right.png", ".json"):
            self.assertEqual(len(list(folder.glob("rest_f*" + suffix))), 12)
        self.assertFalse(list((self.run_dir / "capture").iterdir()))
        self.left_neutral()

    def test_provenance_separates_checkout_from_host_and_splits_wait_without_changing_total(self):
        self.script("proof", 'stage.expect(True, "ok")')
        self.session.commit = "another-host"
        code, result, _ = self.attempt("proof")
        self.assertEqual(code, 0, result)
        context = result["context"]
        self.assertEqual((context["scene"], context["host_commit"]), ("fixture", "another-host"))
        self.assertNotEqual(context["commit"], context["host_commit"])
        self.assertEqual(len(context["dll_sha256"]), 64)
        self.assertEqual(len(context["trial_sha256"]), 64)
        self.assertEqual(len(context["views"]), 2)
        self.assertIn("queue", context["wait"])
        self.assertAlmostEqual(sum(context["wait"].values()), result["seconds"]["wait"], delta=0.02)
        self.assertEqual(context, json.loads((Path(result["evidence"]) / "result.json").read_text())["context"])
        self.assertIn("another-host", (Path(result["evidence"]) / "sheet.html").read_text(encoding="utf-8"))

    def test_build_replaced_while_queued_is_refused_before_job(self):
        self.script("proof", "pass")
        def replace(*args):
            self.dll.write_bytes(b"another mod")
            return self.session
        with mock.patch.object(command, "open_session", replace):
            code, result, _ = self.attempt("proof")
        self.assertEqual(code, 3)
        self.assertIn("changed while waiting", result["why"])
        self.assertFalse((self.run_dir / "trials").exists())

    def test_wait_counts_session_reuse_and_scene_switch_separately(self):
        self.script("proof", "pass")
        for old, key in (("fixture", "reuse"), ("elsewhere", "scene")):
            prior = {"pid": self.session.pid, "created": self.session.created, "scene": old}
            (self.lab / "session.json").write_text(json.dumps(prior))
            code, answer, _ = self.attempt("proof", scene="fixture")
            self.assertEqual(code, 0, answer)
            self.assertEqual(set(answer["context"]["wait"]), {"queue", key})

    def test_a_trial_that_holds_passes_and_leaves_its_evidence(self):
        self.script("smoke", 'stage.look("eyes")\nstage.expect(True, "it shows")\nstage.note(pairs=3)\n')
        code, answer, err = self.attempt("smoke", keep=13)
        self.assertEqual((code, answer["outcome"]), (0, "passed"), answer)
        self.assertEqual(answer["looks"], {"eyes": "passed"})
        self.assertEqual(answer["numbers"]["pairs"], 3)
        self.assertEqual(set(answer["seconds"]), {"build", "wait", "swap", "eyes", "script", "leave", "judge", "total"})
        evidence = Path(answer["evidence"])
        self.assertEqual(evidence, self.run_dir / "trials" / "001-smoke")
        self.assertEqual(sorted(path.name for path in evidence.iterdir()),
                         ["eyes.json", "eyes_left.png", "eyes_right.png", "result.json", "sheet.html"])
        self.assertEqual((self.run_dir / "keep").read_text().split(), ["13"])
        self.assertIn("eyes_left.png", (evidence / "sheet.html").read_text(encoding="utf-8"))
        self.assertEqual(json.loads((evidence / "result.json").read_text())["verdicts"]["eyes"]["metrics"]["words"], 8)
        self.assertIn("[try] script", err)
        self.left_neutral()
        self.assertTrue(self.used.called)
        self.assertEqual(self.attempt("smoke")[1]["evidence"], str(self.run_dir / "trials" / "002-smoke"))

    def test_a_trial_that_leaves_the_player_turned_takes_the_game_back_into_the_scene_of_the_session(self):
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.game.pokes["turn"] = lambda: setattr(self.game, "camera", ([9, 0, 1], [0, 1, 0]))
        self.script("turns", 'stage.ask("poke", "turn")\n')
        with mock.patch.object(scenes, "load", return_value="its save") as load, mock.patch.object(scenes, "travel") as travel:
            code, answer, _ = self.attempt("turns")
            self.assertEqual((code, answer.get("cleanup")), (0, None), answer)
            self.assertEqual((load.call_args.args[1], travel.call_args.args[0]), ("fixture", "its save"))
            name = Path(machine.game_record()["game"]["save_dir"]).name
            self.assertEqual(travel.call_args.args[1], self.run_dir / "profile/Documents" / name)  # counted in this opening's copy
            self.script("stays", 'stage.ask("poke", "nothing")\n')
            self.game.pokes["nothing"] = lambda: None
            self.attempt("stays")
            travel.assert_called_once()  # a trial that left the player where it began leaves the scene alone

    def test_a_trial_that_passed_stays_passed_when_the_way_back_into_the_scene_fails_and_the_session_forgets_the_scene(self):
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.game.pokes["turn"] = lambda: setattr(self.game, "camera", ([9, 0, 1], [0, 1, 0]))
        self.script("turns", 'stage.ask("poke", "turn")\nstage.expect(True, "it held")\n')
        lost = "after A on the wheel: expected [[2, 16, 28, 19]], the game shows [2, 16, 28, 25, 27]; nothing more was pressed"
        with mock.patch.object(scenes, "load", return_value="its save"), \
                mock.patch.object(scenes, "travel", side_effect=machine.Failed(lost)), \
                mock.patch.object(session, "forget_scene") as forget:
            code, answer, _ = self.attempt("turns")
        self.assertEqual((code, answer["outcome"]), (0, "passed"), answer)
        self.assertEqual(answer["also"], [f"broken: the scene: {lost}"])
        self.assertEqual(answer["cleanup"], [f"the scene: {lost}"])
        forget.assert_called_once_with({"lab_dir": str(self.lab)})
        self.assertEqual(json.loads((Path(answer["evidence"]) / "result.json").read_text())["also"], answer["also"])
        self.left_neutral()

    def test_a_scene_that_was_reached_again_is_not_forgotten(self):
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.game.pokes["turn"] = lambda: setattr(self.game, "camera", ([9, 0, 1], [0, 1, 0]))
        self.script("turns", 'stage.ask("poke", "turn")\n')
        with mock.patch.object(scenes, "load", return_value="its save"), mock.patch.object(scenes, "travel"), \
                mock.patch.object(session, "forget_scene") as forget:
            self.assertEqual(self.attempt("turns")[1]["outcome"], "passed")
        forget.assert_not_called()

    def test_what_a_trial_prints_does_not_reach_stdout(self):
        self.script("chatty", 'print("a word on stdout")\nstage.expect(True, "fine")\n')
        code, answer, err = self.attempt("chatty")  # attempt() insists on stdout being one line
        self.assertEqual((code, answer["outcome"]), (0, "passed"))
        self.assertIn("a word on stdout", err)

    def test_an_expectation_that_fails_is_the_mods_doing(self):
        self.script("wrong", 'stage.expect(1 + 1 == 3, "arithmetic holds")\nstage.look("never")\n')
        code, answer, _ = self.attempt("wrong")
        self.assertEqual((code, answer["outcome"], answer["why"]), (1, "failed", "arithmetic holds"))
        self.left_neutral()

    def test_a_script_that_fails_is_broken_and_says_where(self):
        self.script("typo", 'stage.note(a=1)\nstage.nothing_of_the_kind()\n')
        code, answer, _ = self.attempt("typo")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertRegex(answer["why"], r"the script failed: typo.py:\d+ AttributeError")
        self.assertIn("Traceback", json.loads((Path(answer["evidence"]) / "result.json").read_text())["traceback"])
        self.left_neutral()

    def test_ctrl_c_ends_the_trial_and_still_gives_the_game_back(self):
        self.script("stopped", 'stage.ask("set", "eyes.separation", "0")\nraise KeyboardInterrupt\n')
        code, answer, _ = self.attempt("stopped")
        self.assertEqual((code, answer["outcome"], answer["why"]), (3, "broken", "interrupted"))
        self.left_neutral()

    def test_pictures_nobody_can_read_are_unknown_never_a_pass(self):
        self.script("seen", 'stage.look("eyes")\n')
        self.compiled = (self.dll, None)
        code, answer, _ = self.attempt("seen")
        self.assertEqual((code, answer["outcome"], answer["looks"]), (2, "unknown", {"eyes": "unknown"}))
        self.assertIn("judge.exe is not built", answer["why"])
        self.compiled = (self.dll, [sys.executable, "-E", "-c", "print('not json')"])
        self.assertEqual(self.attempt("seen")[1]["why"].split(":")[1].strip()[:21], "judge.exe gave no ans")

    def test_a_judge_that_contradicts_its_own_exit_code_is_not_believed(self):
        self.script("seen", 'stage.look("eyes")\n')
        self.compiled = (self.dll, [sys.executable, "-E", "-c", "import sys; print('{\"verdict\": \"passed\"}'); sys.exit(1)"])
        self.assertEqual(self.attempt("seen")[1]["outcome"], "unknown")

    def test_what_the_judge_says_decides_and_a_failed_look_outweighs_an_unknown_one(self):
        self.script("looks", 'stage.look("fine")\nstage.look("blur")\nstage.look("bad")\n')
        code, answer, _ = self.attempt("looks")
        self.assertEqual((code, answer["outcome"], answer["why"]), (1, "failed", "look bad: the same picture in both eyes"))
        self.assertEqual(answer["looks"], {"fine": "passed", "blur": "unknown", "bad": "failed"})
        self.assertEqual(answer["also"], ["unknown: look blur: too dark to match"])

    def test_a_mod_that_faulted_fails_the_trial_even_if_the_script_was_content(self):
        self.game.pokes["fault"] = lambda: setattr(self.game, "faults", 1)
        self.script("faulting", 'stage.ask("poke", "fault")\nstage.pause(0.05)\n')
        code, answer, _ = self.attempt("faulting")
        self.assertEqual((code, answer["outcome"]), (1, "failed"), answer)
        self.assertIn("access violation", answer["why"])


class Breakdowns(Try):
    def test_a_stand_in_that_dies_breaks_the_trial_and_is_not_given_back_in_vain(self):
        self.game.pokes["die"] = lambda: setattr(self.game, "dead", True)
        self.script("dies", 'stage.look("fine")\nstage.ask("poke", "die")\n')
        code, answer, _ = self.attempt("dies")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertIn("the game stopped answering", answer["why"])
        self.assertEqual(len(answer["cleanup"]), 4)
        self.assertFalse(list((self.lab / "turn").glob("*.ticket")))

    def test_a_simulator_that_stops_answering_breaks_the_trial(self):
        self.game.pokes["silence"] = lambda: setattr(self.sim, "silent", True)
        self.script("silent", 'stage.ask("poke", "silence")\nstage.head(yaw=5)\n')
        code, answer, _ = self.attempt("silent")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertRegex(answer["why"], "the simulator did not take")
        self.assertFalse(self.game.on, "VR went off all the same")

    def test_a_version_that_changes_underneath_breaks_the_trial(self):
        self.script("underneath", 'stage.look("one")\nstage.ask("reload")\nstage.look("two")\n')
        code, answer, _ = self.attempt("underneath")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertRegex(answer["why"], r"the version changed from \d+ to \d+")

    def test_a_version_that_changes_after_the_last_look_is_found_at_the_end(self):
        self.script("late", 'stage.ask("reload")\n')
        self.assertRegex(self.attempt("late")[1]["why"], "the version changed")

    def test_a_game_run_by_another_build_is_not_this_trial(self):
        self.script("other", "pass\n")
        original = self.game.answer
        self.game.answer = lambda words: original(words) | ({"dll": "C:\\somebody\\else.dll"} if words == ["status"] else {})
        self.assertRegex(self.attempt("other")[1]["why"], "the game runs C:.somebody.else.dll")

    def test_a_job_the_game_refuses_is_a_mod_that_does_not_start(self):
        self.script("refused", "pass\n")
        original = self.game.answer
        self.game.answer = lambda words: {"ok": False, "why": "mod.dll did not start: no"} if words[0] == "job" else original(words)
        code, answer, _ = self.attempt("refused")
        self.assertEqual((code, answer["outcome"]), (1, "failed"))
        self.assertIn("did not start", answer["why"])

    def test_a_dll_of_another_checkouts_host_is_cured_once_by_opening_the_game_again(self):
        self.script("again", 'stage.expect(True, "it runs now")\n')
        self.game.refuse_job = 1
        code, answer, err = self.attempt("again")
        self.assertEqual((code, answer["outcome"]), (0, "passed"), answer)
        self.assertEqual(self.opened, [(None, False), (None, True)])
        self.assertEqual([path.name for path in (self.run_dir / "trials").iterdir()], ["001-again"])
        self.assertIn("opening it again", err)
        self.left_neutral()

    def test_a_game_that_still_has_another_host_after_opening_it_again_is_the_benchs_to_fix(self):
        self.script("again", "pass\n")
        self.game.refuse_job = 2
        code, answer, _ = self.attempt("again")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertIn("still has another host", answer["why"])
        self.assertEqual(self.opened, [(None, False), (None, True)], "it is opened again once, not in a loop")

    def test_vr_that_fails_to_come_up_is_the_mods_doing(self):
        self.script("quiet", "pass\n")
        self.game.ready = "failed"
        self.assertEqual(self.attempt("quiet")[1]["outcome"], "failed")

    def test_a_scene_that_is_not_in_free_movement_is_the_benchs(self):
        self.script("quiet", "pass\n")
        self.game.ready, self.game.menu_clear = "waiting", False
        with mock.patch.object(stages.Stage.eyes, "__defaults__", (0.3,)):
            code, answer, _ = self.attempt("quiet")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertIn("not in free movement", answer["why"])

    def test_a_game_that_cannot_be_given_back_spoils_a_trial_that_passed(self):
        self.script("passes", "pass\n")
        self.game.stuck = True
        code, answer, _ = self.attempt("passes")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertRegex(answer["why"], "the game was not left neutral: VR off: VR did not go off")

    def test_the_turn_is_held_during_the_script_and_given_back_after(self):
        self.script("holding", 'import pathlib\nstage.note(tickets=len(list(pathlib.Path(%r).glob("*.ticket"))))\n' % str(self.lab / "turn"))
        self.assertEqual(self.attempt("holding")[1]["numbers"]["tickets"], 1)
        self.assertFalse(list((self.lab / "turn").glob("*.ticket")))


class Before(Try):
    def test_a_build_that_fails_is_broken_with_the_first_lines_and_no_evidence(self):
        def broken():
            raise machine.Failed("build failed:\nfoo.cpp(3): error C2065: 'x': undeclared\nmore")
        self.script("any", "pass\n")
        with mock.patch.object(command, "compile_mod", broken):
            code, answer, err = self.attempt("any")
        self.assertEqual((code, answer["outcome"], answer["evidence"]), (3, "broken", None))
        self.assertIn("error C2065", answer["why"])
        self.assertIn("more", err)

    def test_a_trial_that_does_not_exist_names_those_that_do(self):
        self.script("real", "pass\n")
        code, answer, _ = self.attempt("imaginary")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertIn("the trials are: real", answer["why"])

    def test_a_session_that_cannot_be_had_is_broken(self):
        self.script("any", "pass\n")

        def refuse(settings, scene, fresh=False):
            raise machine.Failed("the screen is held by someone else")
        with mock.patch.object(command, "open_session", refuse):
            code, answer, _ = self.attempt("any")
        self.assertEqual((code, answer["why"]), (3, "the screen is held by someone else"))
        self.assertFalse(list((self.lab / "turn").glob("*.ticket")))

    def test_the_words_after_try_are_checked(self):
        out = io.StringIO()
        for words in ([], ["a", "b"], ["a", "--keep", "x"], ["a", "--scene"], ["a", "--nothing"]):
            with contextlib.redirect_stdout(out):
                self.assertEqual(command.try_command(words), 3, words)
        self.assertEqual(out.getvalue().count("usage: game try <trial>"), 5)

    def test_the_scene_is_asked_of_the_session_owner(self):
        self.script("any", "pass\n")
        self.attempt("any", scene="interior")
        self.assertEqual(self.opened, [("interior", False)])

    def test_a_trial_that_does_not_load_is_broken_not_a_crash(self):
        (self.trials / "bad.py").write_text("def trial(stage:\n")
        (self.trials / "empty.py").write_text("x = 1\n")
        for name in ("bad", "empty"):
            code, answer, _ = self.attempt(name)
            self.assertEqual((code, answer["outcome"]), (3, "broken"))
            self.assertIn(f"trial {name} does not load", answer["why"])

    def test_the_bench_failing_in_a_way_nobody_thought_of_is_still_one_line_and_broken(self):
        self.script("any", "pass\n")
        with mock.patch.object(trial, "finish", side_effect=KeyError("surprise")):
            code, answer, err = self.attempt("any")
        self.assertEqual((code, answer["outcome"]), (3, "broken"))
        self.assertIn("KeyError", answer["why"])
        self.assertIn("Traceback", err)
        self.left_neutral()

    def test_the_session_owner_failing_during_the_trial_is_the_benchs(self):
        self.script("any", 'stage.pause(0.01)\n')
        self.used.side_effect = machine.Failed("the session closed")
        code, answer, _ = self.attempt("any")
        self.assertEqual((code, answer["outcome"], answer["why"]), (3, "broken", "the session closed"))
        self.left_neutral()

    def test_every_option_reaches_the_run(self):
        with mock.patch.object(command, "attempt", return_value=0) as attempt:
            command.try_command(["walk", "--scene", "interior", "--keep", "13", "--full"])
        attempt.assert_called_once_with("walk", "interior", 13, True)

    def test_keeping_a_run_adds_to_the_issues_already_kept(self):
        command.keep_run(self.run_dir, 13)
        command.keep_run(self.run_dir, 7)
        command.keep_run(self.run_dir, 13)
        self.assertEqual((self.run_dir / "keep").read_text().split(), ["13", "7"])


class Session(unittest.TestCase):
    def test_a_trial_steps_back_when_a_person_uses_the_window(self):
        with tempfile.TemporaryDirectory() as temp:
            lab = {"lab_dir": temp}
            command.touch_session(lab)  # no owner wrote anything: a game opened by hand
            (Path(temp) / "session.json").write_text(json.dumps({"state": "ready"}), encoding="utf-8")
            command.touch_session(lab)
            self.assertTrue((Path(temp) / "session.used").exists())
            (Path(temp) / "session.json").write_text(json.dumps({"state": "busy", "why": "someone is using it"}), encoding="utf-8")
            with self.assertRaisesRegex(machine.Failed, "someone is using it"):
                command.touch_session(lab)


class Preferred(unittest.TestCase):
    def test_among_several_the_game_of_the_session_is_meant(self):
        import session
        mine = session.Session(7, 1, Path("run"), "")
        for found, current, wanted in (([7], mine, None), ([3, 7], mine, 7), ([3, 7], None, None)):
            with self.subTest(found), mock.patch.object(game, "running", return_value=found), \
                    mock.patch.object(session, "current", return_value=current), \
                    mock.patch.object(machine, "local_settings", return_value={}):
                self.assertEqual(command.preferred(), wanted)


class Conclusion(unittest.TestCase):
    def look(self, verdict):
        return SimpleNamespace(name="a", verdict={"verdict": verdict, "why": f"{verdict} look"})


    def test_the_worst_thing_found_is_the_outcome_and_the_rest_is_kept(self):
        broken, failed, unknown = ("broken", "the bench"), ("failed", "the mod"), ("unknown", "no evidence")
        for cause, looks, leftovers, expected in (
                (None, [], [], "passed"), (unknown, [], [], "unknown"), (failed, [self.look("unknown")], [], "failed"),
                (broken, [self.look("failed")], [], "broken"), (None, [self.look("failed"), self.look("unknown")], [], "failed"),
                (None, [self.look("unknown")], ["VR off: x"], "unknown"), (None, [], ["VR off: x"], "broken"),
                (failed, [], ["VR off: x"], "failed")):
            with self.subTest(cause=cause, looks=len(looks), leftovers=leftovers):
                self.assertEqual(trial.conclude(cause, looks, leftovers, [])[0], expected)

    def test_a_game_that_could_not_be_taken_back_into_its_scene_is_said_and_spoils_nothing(self):
        lost = f"{stages.SCENE}: after A on the wheel: x"
        for cause, looks, expected in ((None, [], "passed"), (("failed", "the mod"), [], "failed"),
                                       (None, [self.look("unknown")], "unknown"), (("broken", "the bench"), [], "broken")):
            with self.subTest(cause=cause, looks=len(looks)):
                outcome, why, also = trial.conclude(cause, looks, [lost], [])
                self.assertEqual(outcome, expected)
                self.assertIn(f"broken: {lost}", also)
        self.assertEqual(trial.conclude(None, [], [lost, "VR off: x"], [])[:2], ("broken", "the game was not left neutral: VR off: x"))

    def test_private_restore_failure_is_visible_beside_the_failed_measurement(self):
        lost = "the private scene restore: no map"
        self.assertEqual(trial.conclude(("failed", "rope stayed still"), [], [lost], []),
                         ("failed", "rope stayed still", [f"broken: {lost}"]))

    def test_the_cause_comes_first_among_equals(self):
        outcome, why, also = trial.conclude(("failed", "the script said so"), [self.look("failed")], [], [])
        self.assertEqual((outcome, why, also), ("failed", "the script said so", ["failed: look a: failed look"]))


class Trials(unittest.TestCase):
    """Each short trial says what it proves and runs with the stage's commands."""

    def patch_player(self, player):
        player.patch.start()
        self.addCleanup(player.patch.stop)

    def test_the_trials_the_agents_were_promised_are_there_and_say_what_they_prove(self):
        found = trial.names()
        self.assertEqual(sorted(found), sorted("sensorwords noticecorner noticeaim faintdark faintflat waythrice bodystays waydark wayflat besidecost relieflook armsknown cardrank texturehold boxgrip actioncall actionfar actionphoto smoke firststereo head generators glancelow hands handjump handreach handreplay handstop handturn headway headprice headmoves walk menu menus reload same speed cadence sustained listen rumble sway fingers reach "
                                               "holding ledge landing straps strap_pull leanpull openarms turn smoothturn dpad dlss sky people pickup cargo_melee floorpick cargogrip cargoboth cargolimb cargolist glovereach eyes_clouds bodymarks stow buttons hud subtitles wrist crouch viewback roll shoulder sharp panel balance aim draw scanbutton recoil mapback "
                                               "effects room roommove roomflat roommenu roompanel roomout roomring roomtalk shipwalk frames stoop strike twohand jump prompt promptart eyecolour lenses wheel equipment heave heave_spin heave_turn dismount steer boardrun punch magazine handload clarity claritycentre clarityscale claritypq clarityextent toolswheel oneeye oneeyestart oneeyepops oneeyeglitches oneeyecalm centreways oneeyearms oneeyewalk cardcheck cardnone pairflow pairreload paircadence perfscale perffire perfextent toolsplace ammoproof trucklever truckreverse truckseat truckentry truckaccel truckexit handentry dismantle boardbody owngear carrierride wristlocale equipment_catalog grenade_select grenade_launch toolsaim toolscqp toolsconfirm toolsrope toolsropewalk boardreturn ammopart ammoempty ammolast reloadgate ammoheld ammogate ammolongempty ammofeed bodyfit eyecopy terminalvisit toolsterminal toolsadjust wristplans toolscancel toolsropeblock toolsladderblock toolsladderuse ropewalk ropeleave sceneoffers guard_native dodge_native breath_native toolscqpx toolscqpbuild toolscqpblock toolscqpfield toolscqpvisit toolspostopen toolsbridge toolscarry twohand_long twohand_transfer guard_impact scope scopedrop shots sensor toolsropespend shoreline toolsangle toolschiral waterpair fieldview waterreturn p_punch p_wrist p_board p_truck p_gun p_cargo p_grenade glovesonly earmarks guard_arms toolsropepull toolsropewall p_throw ownmagazine ownmagazine_models ownmagazine_variants ownmagazine_physical ownmagazine_edges ownmagazine_vroff p_run p_moto p_breath stand barrelhold gunhold p_holster runpunch care carepad ownframes ownrecord recording ladderdown ledgearmed launchers p_lastgrenade p_gunjump menuopens pointwheel ownpace drink versus toolsropeback heavygun leaves scopes backload shaderwalk toolsstrike flockride marksteady oneeyefaults oneeyeshare pictureforms picturestrip picturesharp picturewhole viewpages goalmarks farmark cordguard prompts toolsroll toolsboth laddergrips aircatch boomerang boomeranghand backlist backlistfull listside labelfar labelgoal gunslap wriststays cargolabel maphands ladderlength reachtap reachhold lowcollect guardblow watchbuzz watchview goalarrow marktrigger truckcargo ridepickup loadsettle loadshove ideascost likeoffer menupoint several wayback wholereturn figures laddertop ladderpull quickpunch truckjump cratehit wholecalm wholecost oneeyechange signlist standing sitewhy ridefire signput toolsmore mapboth maptip lookpush boardjump lentpunch boxthrow boxstrike scenepair boardturbo ladderleft wheelgrip breathwalk glovepunch sprayhand thumbup cloudlens smokeeyes maser combopunch wheelladder breathlow worldtip scenelive boardstrip shoulderheight runpace stillpunch boardbutton escapehold visorrates".split()))
        for name, what in found.items():
            self.assertTrue(what.endswith("."), name)
            self.assertLess(len((Path(trial.TRIALS) / f"{name}.py").read_text().splitlines()), 45, name)

    def test_each_trial_uses_only_what_a_stage_has_and_makes_sense_of_a_game_that_does_what_it_should(self):
        basic = {
            "smoothturn": SmoothTurnPlayer, "eyecopy": EyeProofPlayer, "leaves": LeafPlayer, "ammoproof": AmmoPlayer,
            "reloadgate": ReloadGatePlayer, "stand": StandPlayer, "recording": RecordingPlayer, "firststereo": FirstStereo,
            "cardrank": RankPlayer, "texturehold": StorePlayer, "boxstrike": FoePlayer,
        }
        for name in [name for name in trial.names() if name != "several"]:  # that one runs the others: test_several_trial.py
            self.doCleanups()  # what the stand-in of the trial before it put in place is not for this one
            with self.subTest(name):
                if name == "escapehold":
                    from test_escape_hold import Held
                    self.assertTrue(Held().visit()["released"])
                    continue
                player = HalfRatePlayer() if name in ("cadence", "sustained") else basic.get(name, Player)()
                if name in ("clarity", "clarityscale", "claritypq"):
                    player = ClarityPlayer()
                    if name == "claritypq":
                        player.mutate = lambda _, item: item["eye_copy"].update(transfer="pq_2020", view_format=24)
                if name in ("ropewalk", "ropeleave"):
                    player = RopePlayer()
                if name in ("ledge", "ledgearmed"):
                    player = EdgePlayer() if name == "ledge" else ArmedEdgePlayer()
                if name == "landing":
                    player = LandingPlayer()
                if name in ("care", "carepad"):
                    player = CarePlayer()
                if name == "drink":
                    player = DrinkPlayer()
                if name == "glancelow":
                    player = GlancePlayer()
                if name == "glovesonly":
                    player = GlovesPlayer()
                if name.startswith("tools") or name in ("laddergrips", "ladderleft", "terminalvisit", "ladderdown", "laddertop", "ladderpull"):
                    player = PlacementPlayer.for_trial(name)
                if name in ("toolsroll", "toolsboth", "laddergrips", "ladderleft", "prompts"):
                    player = PromptsPlayer() if name == "prompts" else BothHandsPlayer()
                if name in ("clarityextent", "perfextent"):
                    player = ExtentPlayer()
                if name in ("perfscale", "perffire", "pairflow", "pairreload", "paircadence"):
                    player = PerfPlayer()
                if name in ("ammoempty", "ammolast"):
                    player = EmptyPlayer()
                    player.auto = True
                if name in ("ammoheld", "ammogate", "ammolongempty", "ammofeed"):
                    player = HeldPlayer()
                if name == "ammopart":
                    player = AmmoPartPlayer()
                if name in ("twohand_long", "twohand_transfer"):
                    player = ForeEndPlayer()
                if name in ("barrelhold", "gunhold"):
                    player = BarrelPlayer()
                if name in ("scope", "scopedrop", "scopes", "heavygun", "launchers", "shots", "maser", "smokeeyes"):
                    player = HeavyPlayer() if name == "heavygun" else MaserPlayer() if name == "maser" else ScopePlayer()
                if name.startswith("ownmagazine"):
                    player = ModelPlayer() if name in ("ownmagazine_models", "ownmagazine_variants", "ownmagazine_physical") else MagazinePlayer()
                if name == "wristlocale":
                    player = LocalePlayer()
                if name in ("viewpages", "goalmarks", "farmark", "cordguard", "goalarrow", "loadsettle", "likeoffer", "menupoint"):
                    player = (ArrowPlayer() if name == "goalarrow" else MenusPlayer() if name in ("loadsettle", "likeoffer", "menupoint")
                              else GatePlayer())
                    self.patch_player(player)
                if name in ("aircatch", "boomerang", "boomeranghand"):
                    player = CatchPlayer() if name == "aircatch" else BoomerangPlayer()
                if name in ("menuopens", "watchview"):
                    player = MenuPlayer() if name == "menuopens" else TouchPlayer()
                if name == "scenepair":
                    player = ScenePlayer(tempfile.mkdtemp())
                    self.addCleanup(shutil.rmtree, player.stage.folder, True)
                if name in WORLD or name in ("signlist", "figures"):
                    player = WORLD.get(name, FiguresPlayer if name == "figures" else SignPlayer)()
                if name in ("wayback", "wholereturn", "wholecost", "ideascost", "oneeyestart"):
                    player = {"wayback": ReturnPlayer, "ideascost": IdeasPlayer, "wholereturn": FullCardPlayer, "wholecost": WeighedPlayer, "oneeyestart": OpeningPlayer}[name]()
                    self.patch_player(player)
                    self.addCleanup(shutil.rmtree, player.folder, True)
                if name in ("sensorwords", "noticecorner", "noticeaim", "waythrice", "bodystays", "waydark", "wayflat"):
                    player = NewsPlayer() if name in ("sensorwords", "noticecorner", "noticeaim") else MortalPlayer()
                    self.patch_player(player)
                    self.addCleanup(shutil.rmtree, player.folder, True)
                if name in ("faintdark", "faintflat"):
                    player = FaintPlayer()
                    self.patch_player(player)
                    self.addCleanup(shutil.rmtree, player.folder, True)
                if name.startswith("action") or name in ("marktrigger", "lookpush"):
                    player = ActionPlayer() if name.startswith("action") else PullPlayer()
                    self.patch_player(player)
                    self.addCleanup(shutil.rmtree, player.folder, True)
                if name in ("breathwalk", "breathlow", "runpace", "shoulderheight"):
                    player = {"breathwalk": BreathWalkPlayer, "breathlow": LowPlayer, "runpace": RunnerPlayer, "shoulderheight": ShoulderPlayer}[name]()
                if name == "glovepunch":
                    player = GlovePlayer()
                    self.patch_player(player)
                if name in ("pointwheel", "wheelgrip", "wheelladder"):
                    player = LadderFromWheel() if name == "wheelladder" else WheelPlayer()
                if name in ("shoreline", "waterpair", "fieldview", "waterreturn"):
                    player = WaterPlayer()
                if name == "wristplans":
                    player = RehearsalPlayer()
                if name in ("heave", "heave_spin", "heave_turn"):
                    player = CargoFlightPlayer()
                    player.back = 4
                if name in ("punch", "cargo_melee"):
                    player = MeleePlayer()
                if name in ("cargogrip", "cargoboth", "cargolimb", "boxgrip"):
                    player = CargoGripPlayer() if name == "cargogrip" else CargoBodyPlayer()
                    player.back = 3
                if name == "cratehit":
                    player = CrateBlowPlayer()
                if name == "cargolist":
                    player = CargoListPlayer()
                    player.back = 3
                if name in ("equipment_catalog", "sceneoffers"):
                    player = EquipmentCatalogPlayer()
                if name in ("grenade_select", "grenade_launch"):
                    player = GrenadePlayer()
                if name == "sensor":
                    player = SensorPlayer()
                if name == "promptart":
                    player = PromptPlayer()
                if name == "openarms":
                    player = SpreadPlayer()
                if name == "leanpull":
                    player = LeanPlayer()
                if name == "strap_pull":
                    player = StrapPullPlayer()
                if name in ("guard_native", "guard_impact", "dodge_native", "breath_native"):
                    player = GuardImpactPlayer() if name == "guard_impact" else NativeControlPlayer()
                if name == "guard_arms":
                    player = RaisedArmsPlayer()
                if name in ("boardreturn", "boardbutton"):
                    player = BoardReturnPlayer() if name == "boardreturn" else BoardButtonPlayer()
                player.driving = name in ("dismount", "steer", "boardreturn", "boardbutton", "boardbody", "ridefire")
                if name == "bodyfit":
                    player = BodyFitPlayer()
                if name.startswith("room") or name in ("shipwalk", "scenelive"):
                    player = FilmPlayer() if name == "scenelive" else RoomPlayer(place=None if name == "shipwalk" else 0, talks=name == "roomtalk")
                if name in ("truckentry", "trucklever", "truckreverse", "truckseat", "truckaccel", "truckexit", "truckjump", "handentry"):
                    player = TruckPlayer()
                if name in ("earmarks", "marksteady"):
                    player = EarPlayer()
                if name in ("armsknown", "oneeye", "oneeyearms", "oneeyewalk", "oneeyefaults"):
                    player = OneEyePlayer()
                if name in ("oneeyechange", "oneeyepops", "oneeyeglitches"):
                    player = ChangePlayer()
                if name == "handreplay":
                    player = StopPlayer()
                    few = mock.patch.dict("os.environ", DS2VR_TRIAL_REPLAY=his(Path(player.stage.folder)), DS2VR_TRIAL_AT=".7", DS2VR_TRIAL_STOPS="1")
                    for patch in (few, mock.patch("hand_replay.GLOVE", FIST_AT)): patch.start(), self.addCleanup(patch.stop)
                if name == "handstop":
                    player, few = StopPlayer(), mock.patch.dict("os.environ", DS2VR_TRIAL_STOPS="2")
                    few.start(), self.addCleanup(few.stop)
                if name in ("besidecost", "relieflook"):
                    player = BesidePlayer() if name == "besidecost" else ReliefPlayer()
                    card = mock.patch("gpu_meter.meter", mock.Mock(read=lambda: {"used_mb": 14000, "busy_percent": 60}))
                    card.start(), self.addCleanup(card.stop)
                if name == "oneeyeshare":
                    player = OneEyeSharePlayer()
                if name in ("pictureforms", "picturestrip", "picturesharp", "picturewhole", "wholecalm", "oneeyecalm", "centreways"):
                    player = StripPlayer() if name == "picturestrip" else FormsPlayer()
                if name in ("cardcheck", "cardnone"):
                    player = CardPlayer(own=name == "cardcheck")
                if name in ("versus", "generators", "handjump", "handreach"):
                    player = HandPlayer() if name.startswith("hand") else VersusPlayer(layer=name == "generators")
                    player.flat = name != "handreach"
                if name == "handturn":
                    player = TurningHand()
                if name in ("headway", "headprice", "headmoves"):
                    player = HeadPlayer()
                    player.card.start(), self.addCleanup(player.card.stop)
                if name.startswith("p_"):  # the trials that move like a person
                    player = {"p_punch": PunchPlayer, "p_wrist": WatchPlayer, "p_board": RiderPlayer, "p_truck": DriverPlayer, "p_gun": RiflePlayer, "p_cargo": CratePlayer, "p_throw": FlingPlayer, "p_grenade": ThrowerPlayer, "p_run": RunnerPlayer, "p_moto": BikePlayer, "p_breath": BreathPlayer, "p_holster": HolsterPlayer, "p_gunjump": GunJumpPlayer, "p_lastgrenade": LastGrenadePlayer}[name]()
                if name in ("truckcargo", "ridepickup"):
                    player = BedPlayer() if name == "truckcargo" else RideCasePlayer()
                if name == "dismantle":
                    player = BikePlayer()
                if name in ("boardbody", "owngear", "backload", "carrierride"):
                    player = {"boardbody": SwayPlayer, "owngear": GearPlayer, "backload": GearPlayer, "carrierride": CarrierPlayer}[name]()
                if name in ("lentpunch", "stillpunch", "strike", "combopunch", "boxthrow"):
                    player = {"lentpunch": LentPunchPlayer, "stillpunch": StillPlayer, "strike": ButtonPlayer, "combopunch": ComboPunchPlayer, "boxthrow": StrikePlayer}[name]()
                if name in ("runpunch", "quickpunch"):
                    player = RunPunchPlayer() if name == "runpunch" else QuickPunchPlayer()
                if name in ("backlist", "backlistfull", "loadshove", "cargolabel", "maphands", "mapboth", "maptip", "ladderlength", "reachtap", "reachhold", "lowcollect", "guardblow", "watchbuzz"):
                    player = {"backlistfull": lambda: PackPlayer(large=("12",)), "maphands": MapPlayer, "mapboth": MapPlayer, "maptip": TipPlayer, "ladderlength": LengthPlayer, "reachtap": DoorPlayer, "reachhold": TerminalPlayer,
                              "lowcollect": GatherPlayer, "guardblow": BlowPlayer, "watchbuzz": lambda: NoticePlayer(comes=1)}.get(name, PackPlayer)()
                if name in ("listside", "labelfar", "labelgoal", "gunslap", "wriststays"):
                    player = SignsPlayer()
                if name in ("boardrun", "boardjump", "boardturbo", "boardstrip"):
                    player = player if name == "boardrun" else BoardStripPlayer() if name == "boardstrip" else BoardJumpPlayer()
                    player.driving = player.riding_board = True
                    player.stage.context["scene"] = "open-ground"
                player.straps = name in ("holding", "straps")  # the trials of a scene with something on the back
                player.piece = None if name in ("mapback", "punch", "p_punch", "quickpunch", "lentpunch", "stillpunch", "combopunch", "runpunch") else player.piece  # the trial of a scene with no free piece within a step
                if name == "visorrates":
                    from test_visor_rates import RatesPlayer
                    player = RatesPlayer(self)
                script = trial.load(name)
                if isinstance(player, (PerfPlayer, ReliefPlayer, SignPlayer)):
                    player.run_trial(script)
                else:
                    script(player.stage)
                self.assertTrue(player.stage.look.called or player.stage.picture.called or name in (
                    "visorrates", "besidecost", "relieflook", "armsknown", "boardstrip", "cardrank", "handreplay", "handstop", "handturn", "oneeyefaults", "oneeyestart", "oneeyepops", "oneeyeglitches", "oneeyeshare", "pictureforms", "picturestrip", "picturesharp", "picturewhole", "wholereturn", "oneeyearms", "speed", "cadence", "sustained", "listen", "rumble", "sway", "viewback", "panel", "balance", "scanbutton", "frames", "wholecalm", "oneeyecalm", "centreways", "wholecost", "oneeyechange",
                    "stoop", "twohand", "jump", "floorpick", "strap_pull", "openarms", "prompt", "eyecolour", "lenses", "draw", "wheel", "equipment", "heave", "heave_spin", "heave_turn", "cargo_melee", "quickpunch", "lentpunch", "stillpunch", "breathwalk", "glovepunch", "runpace", "combopunch",
                    "dismount", "steer", "perfscale", "perffire", "pairflow", "pairreload", "paircadence", "ownpace", "cardcheck", "cardnone", "perfextent", "ammoproof", "equipment_catalog", "grenade_select", "grenade_launch", "boardreturn", "ammopart", "ammoempty", "ammolast", "reloadgate", "ammoheld", "ammogate", "ammolongempty", "ammofeed", "eyecopy", "guard_native", "guard_arms", "dodge_native", "breath_native", "twohand_long", "twohand_transfer", "guard_impact", "ownmagazine_edges", "stand", "recording", "versus", "generators", "handjump", "handreach", "headway", "headprice", "headmoves", "aircatch", "boomeranghand", "reachhold", "guardblow", "watchbuzz", "ideascost", "ladderlength"))

    def test_a_pace_that_falls_and_a_rank_that_windows_refuses_fail(self):
        for told in (dict(pace=24), dict(ranked=0), dict(refused=1)):
            with self.subTest(told), self.assertRaises(stages.Failed):
                trial.load("cardrank")(RankPlayer(**told).stage)

    def test_a_landing_that_takes_the_view_down_or_leaves_the_trunk_or_the_pod_in_it_fails(self):
        for fault, problem in (("sinks_too", "leaves the eyes up"), ("whole", "hides trunk and sensor"), ("wears", "hides the pod")):
            with self.subTest(fault), self.assertRaisesRegex(Exception, problem):
                player = LandingPlayer()
                setattr(player, fault, True)
                trial.load("landing")(player.stage)

    def test_a_stick_turn_that_the_mod_shows_by_uneven_steps_fails(self):
        for player, problem in ((SmoothTurnPlayer(), None), (SmoothTurnPlayer(), "even steps"), (SmoothTurnPlayer(turning=False), "no measured")):
            player.uneven = 60 if problem == "even steps" else 0
            with self.subTest(problem):
                if problem:
                    with self.assertRaisesRegex(Exception, problem):
                        trial.load("smoothturn")(player.stage)
                else:
                    trial.load("smoothturn")(player.stage)


if __name__ == "__main__":
    unittest.main()
