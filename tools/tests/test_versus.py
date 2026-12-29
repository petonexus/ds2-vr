import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np
from PIL import Image

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import stage as stages
import trial
import versus
import versus_read as read
from fake_versus import VersusPlayer


def half(degrees):
    turn = np.radians(degrees) / 2
    return [0.0, float(np.sin(turn)), 0.0, float(np.cos(turn))]


def record(number, head=0.0, drawn=0.0, grip=0.0):
    field = [-.9, .9, .9, -.9]
    return {"displayTimeNs": round(number * 1e9 / 90), "head": {"quat": half(head)}, "handR": {"grip": [grip, 1.5, -.4]},
            "views": [{"fovDeg": dict(zip("lrud", np.degrees(field)))}] * 2,
            "submittedProjectionViews": [{"orientation": half(drawn), "fovRadians": field}] * 2}


class Burst(unittest.TestCase):
    def setUp(self):
        self.place = tempfile.TemporaryDirectory()
        self.addCleanup(self.place.cleanup)
        self.folder = Path(self.place.name)

    def keep(self, name, number, picture, **said):
        stem = self.folder / f"vs-{name}_{number:06}"
        for eye in ("left", "right"):
            Image.fromarray(picture.astype(np.uint8)).save(f"{stem}_{eye}.png")
        stem.with_suffix(".json").write_text(json.dumps(record(number, **said)), encoding="utf-8")

    def test_the_age_of_the_head_is_the_shift_between_the_two_curves(self):
        light = np.full((40, 40, 3), 90)
        for number in range(30):  # it turns back half way; pictures are four refreshes old, those between two poses as well
            self.keep("turn", number, light, head=.7 * (15 - abs(number - 15)), drawn=.7 * (15 - abs(max(0, number - 4) - 15)))
        burst = read.frames(self.folder, "turn")
        self.assertAlmostEqual(read.age(burst)["ms"], 4 * 1000 / 90, delta=1)
        said = read.turn(burst)
        self.assertEqual(said["behind_deg"][1], 2.8)
        self.assertGreater(said["bare_percent"][0], 0)
        self.assertEqual(said["black_percent"], [0, 0])

    def test_a_picture_shown_again_is_not_a_new_one(self):
        for number, light in enumerate((50, 60, 60, 70)):
            self.keep("arms", number, np.full((40, 40, 3), light))
        said = read.steps(read.frames(self.folder, "arms"))
        self.assertEqual(said["new_of"], [2, 3])

    def test_the_hand_has_answered_when_most_of_the_change_is_there(self):
        for number in range(24):
            picture = np.full((40, 40, 3), 20)
            picture[10:30, 10:30] = 20 + 200 * min(1, max(0, (number - 9) / 4))  # it moves at 5; half at 11, whole at 13
            self.keep("step1", number, picture, grip=.3 if number >= 5 else 0)
        said = read.answer(read.frames(self.folder, "step1"))
        self.assertEqual(len(said), 1)
        self.assertAlmostEqual(said[0]["half_ms"], 6000 / 90, places=2)
        self.assertAlmostEqual(said[0]["whole_ms"], 8000 / 90, places=2)

    def test_a_picture_of_the_flat_screen_is_no_true_one_and_is_left_out(self):
        for number in range(3):
            self.keep("lean", number, np.full((200, 200, 3), 90))
            self.keep(f"lean-true{number}", 10 + number, np.full((200, 200, 3), 90))
        for flat in (self.folder / "vs-lean_000001.json", self.folder / "vs-lean-true2_000012.json"):
            flat.write_text(json.dumps(json.loads(flat.read_text(encoding="utf-8")) | {"submittedProjectionViews": []}), encoding="utf-8")
        said = read.truths(self.folder, "lean")
        self.assertEqual((len(said["pictures"]), said["flat"]), (1, 1))

    def test_wrong_pixels_are_counted_at_outlines_and_away_from_them(self):
        true = np.zeros((300, 300, 3), np.float32)
        true[:, 150:] = 200
        made = np.zeros_like(true)
        made[:, 153:] = 200  # an outline three pixels off
        said = read.wrong(made, true)
        self.assertGreater(said["edges"], 40)
        self.assertEqual(said["flat"], 0)
        self.assertEqual(read.wrong(true, true)["all"], 0)


class Looks(unittest.TestCase):
    def test_synthetic_sweeps_start_and_finish_centered_and_reverse_ten_times(self):
        angles = np.array(versus.LOOKS)
        self.assertEqual(len(angles), 151)  # 5 seconds at 30 Hz, both endpoints included
        self.assertEqual((angles[0], angles[-1]), (0, 0))
        self.assertLessEqual(max(abs(angles)), 600)  # tenths of a degree
        speed = np.diff(angles)
        directions = np.sign(speed[speed != 0])
        self.assertEqual(np.count_nonzero(np.diff(directions)), 10)

    def test_synthetic_turns_are_followed_even_when_commands_are_unevenly_spaced(self):
        pose, t, sent = versus.looks(1), 0.0, []
        waits = iter([.004, .007, .011, .005] * 400)
        while t < 3:
            sent += [(t, line) for line in pose(t)]
            t += next(waits)
        self.assertTrue(sent[0][1].startswith("head pose 0 1.7 0 "))
        head, turns = float(sent[0][1].split()[5]), [(at, float(line.split()[2])) for at, line in sent[1:]]
        self.assertTrue(all(line.startswith("head orbit ") for _, line in sent[1:]))
        for (at, speed), (then, _) in zip(turns, turns[1:]):
            now = np.interp(1 + at, np.arange(len(versus.LOOKS)) / 30, np.array(versus.LOOKS) / 10)
            self.assertLess(abs(head - now), 1.5, f"at {at:.2f} s")
            head += speed * (then - at)
        self.assertGreater(max(abs(speed) for _, speed in turns), 300)
        self.assertLess(max(abs(speed) for _, speed in turns), 420)


class Trial(unittest.TestCase):
    def run_with(self, player, **ways):
        with mock.patch.dict(os.environ, ways):
            for key in {"DS2VR_OWN_FRAMES", "DS2VR_BENCH_OFXR"} - set(ways):
                os.environ.pop(key, None)
            trial.load("versus")(player.stage)

    def said(self, player):
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_every_move_is_written_down_and_every_burst_is_kept(self):
        player = VersusPlayer(own=True)
        self.run_with(player, DS2VR_OWN_FRAMES="1")
        said = self.said(player)
        self.assertEqual(list(said["rows"]), ["still", "turn", "fast", "looks", "hands", "stick right", "stick left", "walk", "back"])
        self.assertEqual(said["shots"]["turnfull-true5"], 1)
        kept = {name: len(read.frames(player.stage.folder, name)) for name in ("turn", "fast", "reverse", "looks", "arms", "step2", "turnfull")}
        self.assertEqual(kept, {"turn": 32, "fast": 32, "reverse": 32, "looks": 32, "arms": 32, "step2": 32, "turnfull": 8})

    def test_two_builds_take_turns_there_and_back_and_their_pictures_come_before_any_walk(self):
        player, loaded = VersusPlayer(own=True), []
        dlls = [Path(player.stage.folder) / name for name in ("a.dll", "b.dll")]
        for dll in dlls:
            dll.write_bytes(dll.name.encode())
        with mock.patch.object(trial, "swap", lambda stage: loaded.append(stage.dll)):
            self.run_with(player, DS2VR_OWN_FRAMES="1", DS2VR_VERSUS=f"old={dlls[0]};new={dlls[1]}")
        self.assertEqual(loaded, [dlls[0], dlls[1], dlls[1], dlls[0]])
        rows = self.said(player)["rows"]
        self.assertEqual([name for name in rows if name.endswith("still")], ["old1 still", "new2 still", "new3 still", "old4 still"])
        self.assertEqual([name for name in rows if name.endswith("walk")], ["new3 walk", "old4 walk"])
        for label in ("old", "new"):
            self.assertEqual(len(read.frames(player.stage.folder, f"{label}-arms")), 32)
        (Path(player.stage.folder) / "result.json").write_text(json.dumps({"numbers": {"rows": {name: row | {"longest_ms": 12} for name, row in rows.items()}}}))
        out = read.read(player.stage.folder)
        self.assertEqual((sorted(out["visits"]), sorted(out["builds"])), (["new2", "new3", "old1", "old4"], ["new", "old"]))

    def test_a_load_is_set_for_the_comparison_and_taken_back(self):
        player, said = VersusPlayer(own=True), []
        answer = player.stage.ask.side_effect

        def ask(*words, **more):
            if words[0] != "panel":
                return answer(*words, **more)
            said.append(words[1:])
            return {"fit": {"render_scale_percent": 76}}
        player.stage.ask.side_effect = ask
        self.run_with(player, DS2VR_OWN_FRAMES="1", DS2VR_VERSUS_SCALE="100")
        self.assertEqual(said, [(), ("set", "render_scale_percent", "100"), ("set", "render_scale_percent", "76")])
        dll = Path(player.stage.folder) / "a.dll"
        dll.write_bytes(b"a")
        said.clear()
        with mock.patch.object(trial, "swap", lambda stage: said.append("load")):
            self.run_with(player, DS2VR_OWN_FRAMES="1", DS2VR_VERSUS_SCALE="100", DS2VR_VERSUS=f"old={dll};new={dll}")
        self.assertEqual(said, [(), *["load", ("set", "render_scale_percent", "100")] * 4, ("set", "render_scale_percent", "76")])

    def test_a_game_that_stands_still_as_a_burst_begins_still_gives_its_pictures_and_they_are_marked(self):
        player = VersusPlayer(own=True)
        simulate, player.stops = player.stage.sim_forget.side_effect, []

        def stand_still(*lines):  # as the first turn whose pictures are kept begins
            simulate(*lines)
            if "hands" in self.said(player).get("rows", ()) and any(line.startswith("head orbit") for line in lines) and not stopped:
                stopped.append(player.time)
                player.stops = [player.time]
        stopped = []
        player.stage.sim_forget.side_effect = stand_still
        self.run_with(player, DS2VR_OWN_FRAMES="1")
        said = self.said(player)
        self.assertEqual((said["shots"]["turn"], said["shots"]["arms"]), (32, 32))
        self.assertGreater(said["late"]["turn"], 2)
        self.assertNotIn("arms", said["late"])

    def stopping(self, longest, busy):
        """A run whose moves had these longest pauses in milliseconds, beside programs with these process ids."""
        player, longest = VersusPlayer(own=True), iter(longest)
        with (mock.patch.object(versus, "summary", lambda *_: {"seconds": 5, "longest_ms": next(longest, 20), "changed": {}}),
              mock.patch.object(versus.machine, "pids", lambda names: busy if "replay.exe" in names else [])):
            try:
                self.run_with(player, DS2VR_OWN_FRAMES="1")
            except stages.Unknown as problem:
                return list(self.said(player)["rows"]), str(problem)
        return list(self.said(player)["rows"]), None

    def test_moves_with_a_long_stop_beside_other_programs_are_measured_once_more(self):
        rows, problem = self.stopping([20, 4500, 20, 20, 20], [7])
        self.assertIsNone(problem)
        moves = ["still", "turn", "fast", "looks", "hands"]
        self.assertEqual(rows[:10], moves + [f"again {name}" for name in moves])
        self.assertIn("walk", rows)

    def test_a_long_stop_with_nothing_else_running_or_a_second_one_ends_the_comparison(self):
        for longest, busy, moves in (([20, 4500, 20, 20, 20], [], 5), ([20, 4500, 20, 20, 20, 20, 700], [7], 10)):
            rows, problem = self.stopping(longest, busy)
            self.assertEqual(len(rows), moves)
            self.assertRegex(problem, "stood still for .*00 ms")

    def test_a_move_keeps_the_stops_that_the_mod_noted_in_it_and_the_step_that_held_the_headsets_loop(self):
        watch = mock.Mock(ends=[(0, 0), (1, 90), (2, 180)], card=[], layer=[])
        stop = {"shown_gap_ms": 439.1, "game_gap_ms": 18.2, "step": "end the frame", "step_ms": 411.5, "cpu_ms": 900}
        first = {"sample_tick_ms": 1000, "hitches": [stop | {"tick_ms": 900}]}
        last = {"sample_tick_ms": 3000, "hitches": [stop | {"tick_ms": 2000}, stop | {"tick_ms": 900}]}
        self.assertEqual(versus.summary(watch, first, last, 0, 2)["hitches"], [stop | {"tick_ms": 2000}])
        self.assertEqual(versus.summary(watch, {}, {}, 0, 2)["hitches"], [])

    def test_an_opening_with_another_way_of_making_frames_is_not_measured(self):
        with self.assertRaisesRegex(stages.Unknown, "another way"):
            self.run_with(VersusPlayer(own=False), DS2VR_OWN_FRAMES="1")

    def test_nothing_is_measured_while_no_frames_are_made(self):
        with self.assertRaisesRegex(stages.Unknown, "no frames are made"):
            self.run_with(VersusPlayer(own=True, makes=False), DS2VR_OWN_FRAMES="1")


class Moves(unittest.TestCase):
    def test_a_turn_keeps_its_speed_and_stays_within_its_reach(self):
        pose, yaw, speed, yaws, sent = versus.turning(60, 35), None, 0, [], 0
        for t in range(500):
            for line in pose(t / 100):
                sent, words = sent + 1, line.split()
                yaw, speed = (float(words[5]), speed) if words[1] == "pose" else (yaw, float(words[2]))
            yaws.append(yaw)
            yaw += speed / 100
        self.assertLessEqual(max(map(abs, yaws)), 35.7)  # a leg ends at the next look at the clock
        self.assertAlmostEqual(max(abs(b - a) for a, b in zip(yaws, yaws[1:])), .6, places=6)
        self.assertLess(sent, 8)

    def test_no_move_but_the_recorded_one_sends_more_than_four_commands_a_second(self):
        for name, pose in (("still", versus.still()), ("turn", versus.turning(60, 35)), ("hands", versus.arms()), ("lean", versus.lean())):
            self.assertLess(sum(bool(pose(t / 100)) for t in range(500)), 20, name)

    def test_the_state_file_is_read_seldom_while_a_move_is_counted(self):
        player = VersusPlayer(own=True)
        run = versus.Versus(player.stage)
        self.addCleanup(run.close)
        with mock.patch.object(player.stage, "sim_sample", side_effect=AssertionError("waits for an answer")):
            run.move("hands", 3, versus.arms())
        self.assertGreaterEqual(versus.SELDOM, .2)

    def test_an_even_turn_is_asked_for_once_and_goes_back_once(self):
        pose = versus.orbit(120, -60, .5)
        self.assertEqual([pose(t / 10) for t in range(8) if t != 3], [("head pose 0 1.7 0 -60 0 0", "head orbit 120 9000"), (), (), (),
                                                                         ("head orbit -120 9000",), (), ()])

    def test_an_average_weighs_each_move_by_its_time_and_takes_the_old_pictures_out(self):
        row = {"submitted_per_s": 90, "pairs_per_s": 30, "longest_ms": 20, "card_percent": 50, "card_mb": 9000, "card_watts": 150,
               "own": True, "seconds": 1, "changed": {"frames": 90, "frames_repeated": 9, "pairs": 30, "own_made": 60, "own_plain": 21,
                                                      "present_to_copy_us": 4_050_000, "measured_pairs": 81}}
        said = read.averages({"still": row, "turn": row | {"seconds": 3, "card_percent": 70, "changed": {"frames": 270, "frames_repeated": 27}}})
        self.assertEqual((said["new_per_s"], said["old_percent"], said["card_percent"]), (81, 10, 65))
        self.assertEqual((said["made_per_pair"], said["drawn_percent"], said["pair_age_ms"]), (2, 5.8, 50))

    def test_rates_and_waits_come_from_the_simulators_own_count(self):
        class Watched:
            ends = [(0, 0), (.25, 22), (.5, 45), (.75, 54), (1, 77), (1.25, 99)]  # 150 ms without a frame before .75
            card, layer = [(.05, {"busy_percent": 60, "used_mb": 9000, "watts": 150})], []
        said = versus.summary(Watched, {"pairs": 10, "frames": 1}, {"pairs": 13, "frames": 1}, 0, 1.25)
        self.assertAlmostEqual(said["longest_ms"], 160, delta=12)
        self.assertEqual(said["submitted_per_s"], round(99 / 1.25, 1))
        self.assertEqual((said["pairs_per_s"], said["changed"], said["card_percent"]), (2.4, {"pairs": 3}, 60))


if __name__ == "__main__":
    unittest.main()
