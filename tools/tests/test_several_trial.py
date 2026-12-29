"""Several trials in one turn: each has its own outcome, folder and numbers, and the game is given back between them."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import several_trial
import stage as stages
import trial


class Several(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home, self.order, self.left = Path(folder.name), [], []
        self.stage = stages.Stage(1, folder.name, folder.name, "mod.dll")
        for name in ("eyes", "neutral", "begin", "verify"):
            setattr(self.stage, name, mock.Mock())
        self.stage.leave = lambda: (self.order.append("leave"), self.left)[1]
        self.scripts = dict(good=self.good, bad=self.bad, dark=lambda stage: stage.unknown("nothing to see"), torn=lambda stage: 1 / 0)

    def good(self, stage):
        self.order.append("good")
        stage.note(high=3)
        stage.expect(True, "it is so")

    def bad(self, stage):
        self.order.append("bad")
        stage.expect(False, "it is not so")

    def run_with(self, names, clock=lambda: 0):
        with mock.patch.dict("os.environ", DS2VR_TRIAL_NAMES=names), mock.patch.object(trial, "load", self.scripts.__getitem__), \
             mock.patch.object(trial, "swap", lambda stage: self.order.append("swap")):
            several_trial.run_several(self.stage, clock)

    def said(self):
        return {name: row["outcome"] for name, row in self.stage.facts["several"].items()}

    def test_all_that_pass_pass_and_each_begins_anew(self):
        self.scripts["other"] = self.good
        self.run_with("good,other")
        self.assertEqual(self.order, ["good", "leave", "swap", "good"])
        self.assertEqual([row["text"] for row in self.stage.expectations], ["good: it is so", "other: it is so"])
        self.assertEqual(self.stage.folder, self.home)
        self.assertEqual(json.loads((self.home / "other/said.json").read_text())["numbers"], {"high": 3})

    def test_one_that_fails_leaves_the_next_its_turn(self):
        with self.assertRaisesRegex(stages.Failed, r"bad failed \(it is not so\); torn broken .*; dark unknown \(nothing to see\); good passed"):
            self.run_with("bad,torn,dark,good")
        self.assertEqual(self.said(), dict(bad="failed", torn="broken", dark="unknown", good="passed"))

    def test_what_the_bench_breaks_has_a_second_go_at_the_end(self):
        def shy(stage):
            self.order.append("shy")
            if self.order.count("shy") == 1:
                raise machine.Failed("someone is using the game's window")
        self.scripts["shy"] = shy
        self.run_with("shy,good")
        self.assertEqual([step for step in self.order if step in ("shy", "good")], ["shy", "good", "shy"])
        self.assertEqual(self.said(), dict(shy="passed", good="passed"))
        with self.assertRaisesRegex(stages.Unknown, "torn broken"):
            self.run_with("torn")
        self.assertEqual(self.said(), dict(torn="broken"))

    def test_the_scene_is_loaded_again_only_for_who_asks(self):
        def heavy(stage):
            stage.context["restore_private_scene"] = True
        asked = []
        self.scripts["heavy"], leave = heavy, self.stage.leave
        self.stage.leave = lambda: (asked.append(self.stage.context.get("restore_private_scene", False)), leave())[1]
        self.run_with("good,heavy,good,good")
        self.assertEqual(asked, [False, True, False])

    def test_without_a_failure_what_could_not_be_told_is_unknown(self):
        with self.assertRaisesRegex(stages.Unknown, r"good passed; dark unknown"):
            self.run_with("good,dark")

    def test_a_game_that_is_not_given_back_ends_the_row(self):
        self.left = ["VR off: stuck"]
        with self.assertRaisesRegex(stages.Unknown, "dark not reached .*VR off: stuck"):
            self.run_with("good,dark")
        self.assertEqual(self.order, ["good", "leave"])

    def test_none_begins_when_the_time_is_up(self):
        times = iter((0, 10, several_trial.LATEST + 1))
        with self.assertRaisesRegex(stages.Unknown, "dark not reached .the time was up"):
            self.run_with("good,dark", lambda: next(times))

    def test_the_same_one_three_times_is_three_trials(self):
        self.run_with("good,good,good")
        self.assertEqual(self.said(), dict(good="passed", good_2="passed", good_3="passed"))

    def test_two_trials_may_name_a_picture_alike(self):
        def look(stage):
            self.assertEqual(stage.looks, {}, "the first one's picture is not in the way")
            stage.looks["before"] = mock.Mock()
            stage.looks["before"].name = "before"
        self.scripts["look"] = look
        self.run_with("look,look")
        self.assertEqual([look.name for look in self.stage.looks.values()], ["look/before", "look_2/before"])

    def test_no_name_is_no_trial(self):
        with self.assertRaises(stages.Broken):
            self.run_with("")


if __name__ == "__main__":
    unittest.main()
