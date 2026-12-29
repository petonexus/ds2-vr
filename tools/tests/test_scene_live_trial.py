"""The trial of a scene that the game plays: what passes, what each fault is called, and that the way out goes on after it."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]

import scene_live_trial
import stage as stages
import trial
from fake_scene_live import FilmPlayer
from room_trial import SKIPS


class SceneLive(unittest.TestCase):
    def run_with(self, flaw=""):
        self.player = player = FilmPlayer(flaw)
        self.addCleanup(player.box.cleanup)
        trial.load("scenelive")(player.stage)
        return player

    def noted(self):
        return {key: value for call in self.player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_the_window_the_pause_the_body_and_the_other_way_pass_and_the_way_out_goes_on(self):
        player, noted = self.run_with(), self.noted()
        self.assertEqual((player.place_now, player.scene, player.way), (None, False, 1), "outside, and the window left as it was")
        self.assertEqual([answer["ok"] for answer in noted["scene_answers"]], [True] * 9)
        self.assertNotIn("way_out", noted)
        self.assertEqual(player.film_presses, [250] * 3, "one press for the pause, one for the way back, and one after the pause by B")
        self.assertTrue(player.only_menu, "the switch as it was")
        self.assertTrue({"window", "pause_before", "pause_early", "pause_late", "around_ahead", "around_left"} <= set(player.photographs))
        self.assertEqual(noted["scene_pause_changes"]["while_paused"], 0)
        self.assertGreater(noted["scene_pause_changes"]["by_the_press"], 1)
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_scene_that_cannot_be_ended_keeps_what_was_seen_of_it(self):
        player, noted = self.run_with("long"), self.noted()
        self.assertEqual([answer["ok"] for answer in noted["scene_answers"]], [True] * 9)
        self.assertRegex(noted["way_out"], "^not reached: A held down does not end the scene")
        self.assertEqual((player.scene, player.skips, player.way), (True, SKIPS, 1))
        with self.assertRaisesRegex(stages.Failed, "did not fault on the way out"):
            self.run_with("longfault")
        self.player = FilmPlayer("level")
        self.addCleanup(self.player.box.cleanup)
        self.player.fault = "scene_stays"
        with self.assertRaisesRegex(stages.Failed, "the window has depth"):
            trial.load("scenelive")(self.player.stage)
        self.assertRegex(self.noted()["way_out"], "^not reached: A held", "a red scene does not hide it")

    def test_a_film_from_a_file_is_no_scene(self):
        for states, plays in (([6, 7], True), ([19, 33], False), ([33], False)):
            stage = mock.Mock()
            stage.ask.side_effect = lambda *words, states=states: {"states": states} if words == ("scene",) else {"pages": []}
            with mock.patch.object(scene_live_trial, "ACTS", scene_live_trial.ACTS | {19}):
                self.assertEqual((scene_live_trial.playing(stage), scene_live_trial.over(stage)), (plays, not plays), states)

    def test_each_fault_of_the_mod_is_red_by_its_name(self):
        for flaw, reason in (("around", "scene_way 2"), ("flat", "a picture for each eye in the window"), ("level", "the window has depth"),
                             ("other", "moves the player's own body"), ("repeats", "stays the 5.* s that it was watched"), ("holds", "the scene in the window again"),
                             ("back", "the back button pauses no scene"), ("faults", "did not fault")):
            with self.subTest(flaw=flaw), self.assertRaisesRegex(stages.Failed, reason):
                self.run_with(flaw)
            self.assertEqual(self.player.way, 1, flaw)

    def test_what_cannot_be_told_is_left_to_a_person(self):
        for flaw, reason in (("silent", "the mod wrote nothing"), ("deaf", "the pause shows in no page"), ("unsaid", "the pause shows in no page"),
                             ("stiff", "the back button pauses no scene"), ("short", "the scene ended meanwhile"), ("none", "no scene came"),
                             ("old", "no `scene` command")):
            with self.subTest(flaw=flaw), self.assertRaisesRegex(stages.Unknown, reason):
                self.run_with(flaw)
        self.run_with_unknown("unsaid")
        self.assertEqual(self.player.film_presses, [250, 250], "a pause that only the picture shows is closed too")
        self.run_with_unknown("deaf")
        self.assertEqual(self.player.film_presses, [250], "and nothing is pressed again where the film went on")

    def test_a_pause_that_closed_by_itself_is_not_opened_again(self):
        with self.assertRaises(stages.Failed):
            self.run_with("repeats")
        self.assertEqual(self.player.film_presses, [250])

    def test_a_way_that_the_panel_did_not_take_answers_for_nothing(self):
        with self.assertRaisesRegex(stages.Broken, "did not take scene_way 2, it has 1"):
            self.run_with("refused")

    def test_a_line_of_an_older_scene_does_not_answer_for_this_one(self):
        self.player = player = FilmPlayer("silent")
        self.addCleanup(player.box.cleanup)
        log = player.stage.sim_folder / "profile/AppData/Local/ds2vr/ds2vr.log"
        log.parent.mkdir(parents=True)
        log.write_text("[2026-12-26 10:00:00.000] VR: his body in the scene: moved by it, shown\n", encoding="utf-8")
        with self.assertRaisesRegex(stages.Unknown, "the mod wrote nothing"):
            trial.load("scenelive")(player.stage)

    def run_with_unknown(self, flaw):
        with self.assertRaises(stages.Unknown):
            self.run_with(flaw)


if __name__ == "__main__":
    unittest.main()
