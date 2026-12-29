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
             mock.patch.multiple(flock_trial.Flock, **{name: said(name) for name in ("part", "moves", "drive", "visit", "ride", "reduced", "larger", "flat")}):
            flock_trial.run(game.stage)
        return done

    def test_from_the_scene_itself_his_moves_begin_at_once(self):
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="cloud.jsonl")[0], "moves")
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="a.jsonl", DS2VR_TRIAL_SAVE="a.dat")[:2], ["visit", "part"])
        self.assertEqual(self.order(DS2VR_TRIAL_MOVES="steer.jsonl", DS2VR_TRIAL_BIKE="1")[0], "drive")

    def test_on_the_motorcycle_the_steering_begins_only_in_its_saddle(self):
        game, done = Player(), []
        game.stage.context["scene"] = "flock"
        flock = flock_trial.Flock(game.stage)
        with mock.patch.object(flock_trial.Bike, "mount", lambda bike: done.append(("mount", bike.scene))), \
             mock.patch.object(flock, "moves", lambda path: done.append(("steer", path))):
            flock.drive("steer.jsonl")
        self.assertEqual(done, [("mount", "flock"), ("steer", "steer.jsonl")])


class Hunt(unittest.TestCase):
    def hunt(self, guilty):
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
        flock.part = lambda name, seconds: 30 if guilty in out else 8
        flock.hunt()
        self.assertFalse(out)
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_it_finds_the_one_effect_and_shows_that_its_absence_and_nothing_else_brings_the_pace_back(self):
        for guilty in ("effect0", "effect5", "effect10"):
            said = self.hunt(guilty)
            self.assertEqual((said["culprit"], said["paces"]), (guilty, [30, 8, 30]))

    def test_a_pace_that_stays_down_without_any_effect_blames_none(self):
        self.assertEqual(self.hunt("something else")["culprit"], "no particle effect")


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
