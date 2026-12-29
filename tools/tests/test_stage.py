import itertools
import math
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import fake_bench
from fake_player import multiply, rotate, turned
import game
import scenes
import stage as stages


class Bench(unittest.TestCase):
    """A stage on a fake game and a fake simulator, both in this process."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)
        self.run_dir, self.evidence, self.dll = self.dir / "run", self.dir / "001-test", self.dir / "mod.dll"
        self.run_dir.mkdir()
        self.evidence.mkdir()
        self.dll.write_bytes(b"mod")
        self.game = fake_bench.Game(self.dll)
        self.sim = fake_bench.Sim(self.run_dir, self.game.pid)
        self.sim.start()
        self.addCleanup(self.end_simulator)
        patch = mock.patch.object(game, "ask", self.game.ask)
        patch.start()
        self.addCleanup(patch.stop)
        self.stage = stages.Stage(self.game.pid, self.run_dir, self.evidence, self.dll)
        self.stage.sim_patience, self.stage.picture_patience = 2, 1

    def end_simulator(self):
        self.sim.stop.set()
        self.sim.join(5)

    def up(self):
        """VR is on, both eyes are up, the trial has begun."""
        self.stage.version = self.game.ask(["job", str(self.dll)])["version"]
        self.stage.eyes()
        self.stage.begin()


class ControllerReady(Bench):
    def test_a_swap_waits_for_a_new_poll_of_the_live_virtual_controller(self):
        self.game.pad_samples = [(10, False, True), (10, True, True), (11, True, False), (12, True, True)]
        self.up()
        self.assertEqual(self.game.pad_samples, [])
        self.assertFalse(any(line.startswith("pad right") for line in self.game.asked))

    def test_a_controller_that_is_never_polled_breaks_the_setup_before_any_button(self):
        self.game.pad_samples = [(42, True, True)] * 16
        times = iter([0, 0, 0, 0, 0, 0, 1, 2, 3, 5, 6, 7, 8, 9, 10])
        self.stage.clock = lambda: next(times)
        with self.assertRaisesRegex(stages.Broken, "controller"):
            self.up()


class Stance(Bench):
    """The trial before ended with the head down: the game still crouches as the next session begins."""

    def crouch(self, gets_up=True):
        self.stance, answer = 1, self.game.answer
        self.game.answer = lambda words: {"ok": True, "stance": self.stance} if list(words) == ["arms", "stance"] else answer(words)
        self.stage.sleep = lambda seconds: None
        self.pushes = []

        def stick(x, y, side="l"):
            self.pushes.append((side, y))
            if side == "r" and y < -.65 and gets_up:
                self.stance = 1 - self.stance
        self.stage.stick = stick

    def test_a_player_who_crouches_stands_up_before_the_script(self):
        self.crouch()
        self.up()
        self.assertEqual((self.stance, self.pushes), (0, [("r", -1), ("r", 0)]))

    def test_a_player_who_stands_is_left_alone(self):
        self.crouch()
        self.stance = 0
        self.up()
        self.assertEqual(self.pushes, [])

    def test_a_player_who_stays_down_breaks_the_trial(self):
        self.crouch(gets_up=False)
        with self.assertRaisesRegex(stages.Broken, "still crouched"):
            self.up()


class Weapon(Bench):
    def setUp(self):
        super().setUp()
        self.stage.sleep = lambda seconds: None
        self.up()

    def test_a_weapon_comes_out_and_goes_away_by_the_d_pad_and_the_eyes_are_back(self):
        self.assertTrue(self.stage.weapon(True))
        self.assertEqual((self.game.weapon_out, self.game.state), (True, "eyes"))
        self.assertTrue(self.stage.weapon(False))
        self.assertEqual((self.game.weapon_out, self.game.state), (False, "eyes"))

    def test_a_press_that_is_lost_is_pressed_again_and_one_that_is_not_needed_is_not_pressed(self):
        self.game.lost = 1
        self.assertTrue(self.stage.weapon(True))
        self.assertEqual(self.game.asked.count("pad right 150"), 2)
        self.stage.weapon(True)
        self.assertEqual(self.game.asked.count("pad right 150"), 2)

    def test_a_game_that_draws_no_weapon_says_so_after_three_presses(self):
        self.game.draws = False
        self.assertFalse(self.stage.weapon(True))
        self.assertEqual([line for line in self.game.asked if line.startswith("pad right")], ["pad right 150", "pad right 150", "pad right 700"])

    def test_a_weapon_that_stays_out_breaks_the_trial(self):
        self.stage.weapon(True)
        self.game.holsters = False
        with self.assertRaisesRegex(stages.Broken, "stayed out.*weapon True"):
            self.stage.weapon(False)

    def test_a_right_hand_that_holds_on_after_the_weapon_is_away_breaks_the_trial_but_one_that_held_something_before_does_not(self):
        self.stage.weapon(True)
        self.game.stuck_hand = True
        with self.assertRaisesRegex(stages.Broken, "right hand True"):
            self.stage.weapon(False)
        self.stage.right_before = True
        self.assertTrue(self.stage.weapon(False))

    def test_vr_gets_the_arms_back_once_the_weapon_is_out_or_away(self):
        for out in (True, False):
            self.game.asked.clear()
            self.stage.weapon(out)
            after = self.game.asked[len(self.game.asked) - self.game.asked[::-1].index("arms stop"):]  # each look stops the one before
            self.assertNotIn("arms start", after)

    def test_hands_from_an_observation_that_ended_are_not_believed_and_the_trial_breaks_with_the_reason(self):
        self.stage.clock = itertools.count(0, .05).__next__
        for ends, reason in (("refused", "enter exploration"), ("lost", "'context_lost': True"), ("blind", "'armed': True, 'sampled': 0")):
            with self.subTest(ends):
                self.game.lost, self.game.looks_left, self.game.look_ends = 3, 1, ends  # seen once, before the first press
                with self.assertRaisesRegex(stages.Broken, rf"VR off, D-pad right pressed for \[150\] ms; the observation: .*{reason}.*menu clear True"):
                    self.stage.weapon(True)

    def test_with_vr_back_the_hands_are_those_that_vr_reads_and_not_the_last_ones_from_before(self):
        self.game.arms_late = 2
        self.assertTrue(self.stage.weapon(True))
        self.assertEqual(self.game.arms_late, 0)
        self.assertNotIn("arms start", self.game.asked[len(self.game.asked) - self.game.asked[::-1].index("vr on"):])  # only VR arms it there
        self.stage.clock, self.game.arms_late = itertools.count(0, .05).__next__, 10000
        with self.assertRaisesRegex(stages.Broken, "VR on.*'armed': False"):
            self.stage.weapon(False)

    def test_the_frames_of_the_session_vr_comes_back_with_are_counted_from_its_start(self):
        self.game.frames += 100000  # a long session before the draw: the next one starts again from nothing
        self.stage.first = self.stage.snapshot()
        self.stage.weapon(True)
        self.assertLess(self.stage.first["vr_frames"], 1000)  # else verify finds the frames of the new session behind the old ones

    def test_a_weapon_drawn_twice_still_knows_the_right_hand_from_before_it(self):
        self.stage.weapon(True)
        self.stage.weapon(True)
        self.assertTrue(self.stage.weapon(False))

    def test_a_body_gone_from_the_view_path_breaks_the_trial_even_when_the_weapon_is_away(self):
        self.game.hidden = True
        with self.assertRaisesRegex(stages.Broken, "20 columns in the view path"):
            self.stage.weapon(False)


class Simulator(Bench):
    def test_a_batch_is_applied_before_sim_returns_and_each_is_a_second_newer_than_the_last(self):
        self.stage.head(yaw=20)
        self.stage.stick(0, 1)
        self.assertEqual([lines for _, lines in self.sim.batches], [["head pose 0 1.7 0 20 0 0"], ["stick l 0 1"]])
        self.assertGreaterEqual(self.sim.batches[1][0] - self.sim.batches[0][0], 1_000_000_000)

    def test_intermediate_stroke_steps_confirm_input_without_waiting_for_the_game(self):
        with mock.patch.object(self.stage, "ask", wraps=self.stage.ask) as ask:
            self.stage.sim_sample("grip r 1")
            self.assertEqual(self.sim.batches[-1][1], ["grip r 1"])
            ask.assert_not_called()
            self.stage.sim("grip r 0")
            ask.assert_called_once_with("vr", "status")
        self.sim.refuse = "grip r"
        with self.assertRaisesRegex(stages.Broken, "refused.*grip r"):
            self.stage.sim_sample("grip r 1")

    def test_a_forgotten_batch_is_written_without_a_look_at_the_state_file(self):
        with mock.patch.object(self.stage, "state", side_effect=AssertionError("the state file was read")):
            self.stage.sim_forget("head orbit 60 9000")
        self.stage.sleep(.2)
        self.stage.sim("input clear")
        self.assertIn(["head orbit 60 9000"], [lines for _, lines in self.sim.batches])

    def test_the_first_batch_is_newer_than_what_an_earlier_trial_left_in_the_file(self):
        (self.run_dir / "command.txt").write_text("input clear\n")
        future = time.time() + 600
        import os
        os.utime(self.run_dir / "command.txt", (future, future))
        time.sleep(0.05)
        self.stage.press("a")
        self.assertGreater((self.run_dir / "command.txt").stat().st_mtime, future)

    def test_a_simulator_that_stops_answering_breaks_the_trial(self):
        self.sim.silent = True
        with self.assertRaisesRegex(stages.Broken, "did not take `head pose"):
            self.stage.head()

    def test_a_command_the_simulator_refuses_breaks_the_trial_with_its_words(self):
        self.sim.refuse = "hand l"
        with self.assertRaisesRegex(stages.Broken, "refused.*hand l valid off.*unknown command"):
            self.stage.hands(left=None)

    def test_hands_and_the_neutral_pose_say_what_they_mean(self):
        self.stage.hands(left=None, right=(0.3, 1.6, -0.3, 0, 70, 0))
        self.stage.neutral()
        first, second = (lines for _, lines in self.sim.batches)
        self.assertEqual(first, ["hand l valid off", "hand r grip pose 0.3 1.6 -0.3 0 70 0", "hand r valid on"])
        self.assertIn("head pose 0 1.7 0 0 0 0", second)
        self.assertIn("fov profile", second)
        self.assertIn("hand l grip pose -0.17 1.5 -0.42 0 70 0", second)
        self.assertEqual(second[0], "input clear")

    def test_point_turns_the_aim_pose_of_a_controller_toward_a_point_and_lets_the_other_hand_rest(self):
        for side, at in (("r", (0.25, 1.55, -1.0)), ("r", (-0.4, 1.0, -0.8)), ("l", (-0.3, 1.9, -1.2)), ("l", (0.2, 1.3, -0.5))):
            self.stage.point(at, side)
            lines = self.sim.batches[-1][1]
            x, y, z, *turn = map(float, next(line for line in lines if line.startswith(f"hand {side} grip pose")).split()[4:])
            way = rotate(multiply(turned(*turn), turned(0, -40)), (0, 0, -1))  # the grip turned by the simulator's default aim trim
            wanted = [a - b for a, b in zip(at, (x, y, z))]
            along = sum(a * b for a, b in zip(wanted, way))
            self.assertGreater(along, 0, (side, at))
            self.assertAlmostEqual(math.dist(wanted, [along * a for a in way]), 0, places=4, msg=(side, at))
            self.assertEqual(math.copysign(1, x), 1 if side == "r" else -1)
            other = "l" if side == "r" else "r"
            self.assertIn(f"hand {other} grip pose {' '.join(map(str, stages.REST[other]))}", lines)
        with self.assertRaises(ValueError):
            self.stage.point((0, 1, -1), "x")


class Looking(Bench):
    def setUp(self):
        super().setUp()
        self.up()

    def test_a_look_keeps_both_eyes_at_half_size_with_the_numbers_of_its_moment(self):
        self.stage.head(yaw=10)
        look = self.stage.look("first")
        self.assertEqual(sorted(path.name for path in self.evidence.iterdir()), ["first.json", "first_left.png", "first_right.png"])
        self.assertTrue(look.left.read_bytes().startswith(b"\x89PNG"))
        self.assertIn("capture size 258 276", self.sim.lines)
        self.assertEqual(look.numbers["version"], self.stage.version)
        self.assertEqual(look.numbers["size"], [258, 276])
        self.assertEqual(look.numbers["moved"]["head"], [0, 0, 0])
        self.assertEqual(list((self.run_dir / "capture").iterdir()), [], "nothing is left in the simulator's folder")

    def test_full_asks_for_the_size_of_the_headset(self):
        self.stage.full = True
        self.stage.look("whole")
        self.assertIn("capture size 516 552", self.sim.lines)

    def test_one_look_can_ask_for_the_size_of_the_headset_by_itself(self):
        self.stage.look("half")
        self.stage.look("whole", full=True)
        self.stage.look("half_again")
        sizes = [line for line in self.sim.lines if line.startswith("capture size")]
        self.assertEqual(sizes, ["capture size 258 276", "capture size 516 552", "capture size 258 276"], "only that look is full")

    def test_the_lens_comes_from_the_headset_of_that_picture(self):
        look = self.stage.look("lensed")
        self.assertEqual(look.lens, (1.37638, 0.96569, 0.96569, 1.37638))
        self.assertEqual(look.words()[0:3], ["pair", str(look.left), str(look.right)])
        self.assertEqual(look.words()[-5:], ["--lens", "1.37638", "0.96569", "0.96569", "1.37638"])

    def test_nothing_shown_is_tried_again_and_then_cannot_be_told(self):
        self.sim.empty = 2
        self.assertTrue(self.stage.look("late").left.exists())
        self.sim.empty = 9
        with self.assertRaisesRegex(stages.Unknown, "showed nothing in 4 tries"):
            self.stage.look("never")

    def test_a_picture_the_simulator_cannot_save_is_said_at_once(self):
        self.sim.cannot_save = True
        self.stage.picture_patience = 30
        started = time.monotonic()
        with self.assertRaisesRegex(stages.Broken, "could not save the picture"):
            self.stage.look("lost")
        self.assertLess(time.monotonic() - started, 20, "it did not wait for the picture patience")

    def test_each_kind_of_look_tells_the_judge_what_to_check(self):
        a = self.stage.look("a")
        moved = self.stage.look("moved", moved="a")
        same = self.stage.look("same", same=True)
        self.assertEqual(moved.words()[3:6], ["--previous", str(a.left), str(a.right)])
        self.assertEqual(same.words(), ["same", str(same.left), str(same.right), "--control", str(same.left), str(same.next)],
                         "the control is the left eye at two moments, never a left and a right")

    def test_a_turn_is_judged_by_the_angles_of_the_head_in_both_looks(self):
        a = self.stage.look("a")
        turned = self.stage.look("turned", turned="a")
        self.assertEqual(turned.words()[:6], ["turned", str(turned.left), str(turned.right), "--previous", str(a.left), str(a.right)])
        self.assertEqual(turned.words()[-2:], ["--yaw", "0"], "the simulator's head did not turn between them")
        with self.assertRaisesRegex(ValueError, "moved or as turned"):
            self.stage.look("both", moved="a", turned="a")

    def test_the_noise_of_a_scene_is_the_first_later_frame_that_shows_anything_new(self):
        self.sim.fresh = 2  # the second frame repeats the first: the simulator is faster than the game
        same = self.stage.look("same", same=True)
        self.assertNotEqual(same.next.read_bytes(), same.left.read_bytes())
        self.assertEqual(list((self.run_dir / "capture").iterdir()), [], "the rest of the burst is not kept")
        self.sim.fresh = 99  # a game that stands still has no noise
        still = self.stage.look("still", same=True)
        self.assertEqual(still.next.read_bytes(), still.left.read_bytes())

    def test_a_name_is_used_once_and_only_known_looks_can_be_compared(self):
        self.stage.look("one")
        with self.assertRaises(ValueError):
            self.stage.look("one")
        with self.assertRaises(KeyError):
            self.stage.look("two", moved="nothing")

    def test_a_look_waits_for_pairs_in_the_eyes_and_for_pictures_on_a_screen(self):
        self.stage.head(yaw=3)
        self.game.pairs_stuck = True  # the pictures go on, the pairs do not
        with mock.patch.object(self.stage, "clock", iter(range(0, 100, 3)).__next__), \
                self.assertRaisesRegex(stages.Failed, "the game to show the last move"):
            self.stage.look("stuck")
        self.game.pairs_stuck, self.game.state = False, "screen"  # on a screen no pairs are drawn, and the pictures are what counts
        self.assertTrue(self.stage.look("screen").left.exists())

    def test_a_version_that_changes_underneath_breaks_the_trial(self):
        self.game.version += 1
        with self.assertRaisesRegex(stages.Broken, "version changed from 2 to 3"):
            self.stage.look("other")


class Waiting(Bench):
    def test_eyes_waits_for_the_state_the_stage_was_built_for(self):
        self.game.ready = "screen"
        self.stage = stages.Stage(self.game.pid, self.run_dir, self.evidence, self.dll, ready="screen")
        self.assertEqual(self.stage.eyes()["state"], "screen")

    def test_the_stand_in_s_screen_does_not_count_for_the_game(self):
        self.game.ready, self.game.menu_clear = "screen", None
        with self.assertRaisesRegex(stages.Broken, "not in free movement"):
            self.stage.eyes(seconds=0.3)

    def test_a_scene_in_free_movement_that_gets_no_eyes_is_the_mods_doing(self):
        self.game.ready = "waiting"
        self.game.menu_clear = True
        with self.assertRaisesRegex(stages.Failed, "no eyes after 0.3 s; the mod says: waiting for exploration"):
            self.stage.eyes(seconds=0.3)
        self.assertEqual(set(self.stage.facts["no_eyes"]), {"after_s", "screen", "room", "menu"}, "what the mod said as the wait ended")

    def test_a_session_that_fails_ends_the_wait_with_its_reason(self):
        self.game.ready = "failed"
        with self.assertRaisesRegex(stages.Failed, "VR is failed"):
            self.stage.eyes()

    def test_the_players_room_is_asked_for_once_the_session_has_its_panel(self):
        """The flat screen has that room while the player's setting is off, and the panel that takes it comes a moment after VR."""
        for scene, asked in (("private-room", 3), ("open-ground", 0)):
            self.stage.context, sets, game_ask = {"scene": scene}, [], stages.game.ask

            def ask(words, *rest, **more):
                if list(words)[:2] == ["panel", "set"]:
                    sets.append(words)
                    return {"ok": len(sets) == 3}
                answer = game_ask(words, *rest, **more)
                return answer | {"state": "screen"} if list(words) == ["vr", "status"] and len(sets) < asked else answer

            with self.subTest(scene), mock.patch.object(stages.game, "ask", ask):
                self.assertEqual(self.stage.eyes(seconds=3)["state"], "eyes")
                self.assertEqual([list(words) for words in sets], [["panel", "set", "room_first_person", "1"]] * asked)

    def test_until_gives_the_value_and_too_late_is_the_mods_doing(self):
        self.assertEqual(self.stage.until("a number", lambda: 7, 1), 7)
        with self.assertRaisesRegex(stages.Failed, "never: not after 0.2 s"):
            self.stage.until("never", lambda: False, 0.2)

    def test_too_late_after_a_fault_says_the_fault(self):
        self.game.faults = 1
        with self.assertRaisesRegex(stages.Failed, "the mod faulted: access violation"):
            self.stage.until("anything", lambda: False, 0.1)

    def test_a_game_that_stops_answering_breaks_the_trial(self):
        self.game.dead = True
        with self.assertRaisesRegex(stages.Broken, "the game stopped answering"):
            self.stage.ask("status")

    def test_a_game_that_does_not_reply_in_time_breaks_the_trial(self):
        self.game.hook = lambda words: time.sleep(0.5)
        with self.assertRaisesRegex(stages.Broken, "did not answer `status` in 0.1 s"):
            self.stage.ask("status", patience=0.1)

    def test_an_expectation_is_written_down_and_when_it_fails_the_mod_is_wrong(self):
        self.stage.expect(True, "this holds")
        with self.assertRaisesRegex(stages.Failed, "that does not"):
            self.stage.expect(False, "that does not")
        self.assertEqual(self.stage.expectations, [{"text": "this holds", "ok": True}, {"text": "that does not", "ok": False}])


class Held(Bench):
    """What every trial is held to, and what is given back."""

    def test_a_good_trial_passes_every_check(self):
        self.up()
        self.stage.pause(0.05)
        self.assertTrue(self.stage.verify()["frames"] > self.stage.first["frames"])

    def test_each_way_to_go_wrong_has_its_outcome(self):
        self.up()
        for change, kind, text in (
                (lambda: self.sim.change(runtime="oculus"), stages.Broken, "not the simulator"),
                (lambda: self.sim.change(runtime="xr-sim") or setattr(self.game, "faults", 1), stages.Failed, "the mod faulted: access violation"),
                (lambda: setattr(self.game, "faults", 0) or self.sim.change(discarded=3), stages.Failed, "discarded 3 frames"),
                (lambda: self.sim.change(discarded=0) or setattr(self.game, "version", 9), stages.Broken, "version changed from 2 to 9")):
            change()
            with self.subTest(text), self.assertRaisesRegex(kind, text):
                self.stage.verify()

    def test_a_mod_that_dies_under_a_look_is_the_mods_doing_and_not_another_build(self):
        self.up()
        self.game.faults, self.game.version = 1, 0  # a fault turns the mod off, and the host then runs version 0
        with self.assertRaisesRegex(stages.Failed, "the mod faulted: access violation"):
            self.stage.look("after")

    def test_frames_the_simulator_discarded_before_the_trial_are_not_this_trials(self):
        self.sim.change(discarded=5)
        self.up()
        self.assertTrue(self.stage.verify())
        self.sim.change(discarded=7)
        with self.assertRaisesRegex(stages.Failed, "discarded 2 frames"):
            self.stage.verify()

    def test_the_scene_not_being_what_a_trial_needs_is_the_benchs(self):
        with self.assertRaisesRegex(stages.Broken, "not on foot"):
            self.stage.broken("not on foot")

    def test_frames_that_stop_are_the_mods_doing(self):
        self.up()
        self.end_simulator()  # the simulator's frame counter stands still
        self.stage.first = self.stage.snapshot()  # it may have shown one more frame on its way out
        with mock.patch.object(self.stage, "clock", iter([0, 0, 9, 9, 9]).__next__):
            with self.assertRaisesRegex(stages.Failed, "frames stopped"):
                self.stage.verify()

    def test_leaving_puts_everything_back(self):
        self.up()
        self.stage.ask("set", "eyes.separation", "0")
        self.stage.head(yaw=30)
        self.assertEqual(self.stage.leave(), [])
        self.assertFalse(self.game.on)
        self.assertEqual(self.game.values, {"eyes.separation": 1})
        self.assertIn("head pose 0 1.7 0 0 0 0", self.sim.batches[-1][1])

    def test_a_menu_that_a_failed_script_left_open_is_closed_after_vr_is_off(self):
        self.up()
        game_ask, pages = self.game.ask, [[2, 16, 28]]

        def ask(words, *rest, **more):
            return {"ok": True, "pages": pages[0]} if list(words) == ["menu"] else game_ask(words, *rest, **more)

        def leave(ask, say, deadline):
            self.assertFalse(self.game.on, "the session would still own the controller")
            self.assertEqual(ask("menu")["pages"], [2, 16, 28])
            pages[0] = []

        with mock.patch.object(stages.game, "ask", ask), mock.patch.object(scenes, "leave", side_effect=leave) as left:
            self.assertEqual(self.stage.leave(), [])
            left.assert_called_once()
            self.assertEqual(self.stage.leave(), [])
            left.assert_called_once()  # with none open nothing is pressed

    def test_leaving_says_what_could_not_be_given_back_and_does_not_wait_for_a_dead_simulator(self):
        self.up()
        self.sim.silent = True
        started = time.monotonic()
        problems = self.stage.leave()
        self.assertLess(time.monotonic() - started, 4)
        self.assertEqual(len(problems), 1)
        self.assertRegex(problems[0], "the simulated player: .*did not take")
        self.assertFalse(self.game.on, "VR went off all the same")

    def test_a_trial_that_left_the_player_turned_takes_the_game_back_into_its_scene(self):
        reloads = []
        self.stage.reload = lambda ask, say: reloads.append(self.game.on)
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.up()
        self.game.camera = ([9, 0, 1], [0, 1, 0])  # turned a quarter round: facing a wall, say, that the next trial would see
        self.assertEqual(self.stage.leave(), [])
        self.assertEqual(reloads, [False], "once, and after VR was off")

    def test_a_player_where_it_began_or_a_game_that_does_not_say_is_left_where_it_is(self):
        reloads = []
        self.stage.reload = lambda ask, say: reloads.append(True)
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.up()
        self.game.camera = ([9.2, 0.1, 1], [1, 0.1, 0])  # a short step and a glance
        self.assertEqual(self.stage.leave(), [])
        self.game.camera = None
        self.up()
        self.assertEqual(self.stage.leave(), [])
        self.assertEqual(reloads, [])

    def test_a_construction_attempt_reloads_the_private_scene_even_if_the_player_stayed_put(self):
        reloads = []
        self.stage.reload = lambda ask, say: reloads.append(self.game.on)
        self.up()
        self.stage.context["restore_private_scene"] = True
        self.assertEqual(self.stage.leave(), [])
        self.assertEqual(reloads, [False])
        self.assertTrue(self.stage.facts["private_scene_restored"])

    def test_a_scene_that_cannot_be_reached_again_is_said(self):
        def stuck(ask, say):
            raise RuntimeError("the load list did not open")
        self.stage.reload = stuck
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.up()
        self.game.camera = ([12, 0, 1], [1, 0, 0])  # three metres away
        self.assertEqual(self.stage.leave(), ["the scene: the load list did not open"])

    def test_a_scene_that_cannot_be_reached_again_leaves_no_menu_open(self):
        game_ask, pages = self.game.ask, [[]]

        def ask(words, *rest, **more):
            return {"ok": True, "pages": pages[0]} if list(words) == ["menu"] else game_ask(words, *rest, **more)

        def stuck(ask, say):
            pages[0] = [2, 16, 28, 25, 27]  # the way ended on a page of the terminal, as on 2026-12-18
            raise RuntimeError("the wheel did not lead to System")

        def leave(ask, say, deadline):
            self.assertFalse(self.game.on, "the session would still own the controller")
            self.assertEqual(ask("menu")["pages"], [2, 16, 28, 25, 27])
            pages[0] = []

        self.stage.reload = stuck
        self.game.camera = ([9, 0, 1], [1, 0, 0])
        self.up()
        self.game.camera = ([12, 0, 1], [1, 0, 0])
        with mock.patch.object(stages.game, "ask", ask), mock.patch.object(scenes, "leave", side_effect=leave) as left:
            self.assertEqual(self.stage.leave(), [f"{stages.SCENE}: the wheel did not lead to System"])
            left.assert_called_once()  # after the way back failed, and not before it, when no menu was open
        self.assertEqual(pages[0], [])

    def test_a_game_that_died_cannot_be_given_back(self):
        self.up()
        self.game.dead = True
        self.assertEqual(len(self.stage.leave()), 4)


class Swapping(Bench):
    def test_touching_the_dll_waits_for_the_new_version_and_the_eyes_and_counts_from_there(self):
        self.up()
        game_ask = self.game.ask

        def watch(words, *rest, **more):
            reply = game_ask(words, *rest, **more)
            if words == ["status"] and self.dll.stat().st_mtime > watch.stamp:  # the host sees the file change
                self.game.version += 1
                watch.stamp = self.dll.stat().st_mtime
            return reply

        watch.stamp = self.dll.stat().st_mtime
        with mock.patch.object(game, "ask", watch):
            seconds = self.stage.swap()
        self.assertGreaterEqual(seconds, 0)
        self.assertEqual(self.stage.version, self.game.version)
        self.assertEqual(self.stage.first["version"], self.game.version)


if __name__ == "__main__":
    unittest.main()
