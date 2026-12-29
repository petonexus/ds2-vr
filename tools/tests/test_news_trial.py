"""tools/news_trial.py and the deaths of tools/dark_trial.py over stand-ins: each fault is told by its own words."""
import math
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import news_trial
import stage as stages
import trial
from fake_news import MortalPlayer, NewsPlayer


class NewsTrial(unittest.TestCase):
    def runs(self, name, kind, fault=None, **told):
        player = kind(fault, **told)
        self.addCleanup(shutil.rmtree, player.folder, True)
        with player.patch: trial.load(name)(player.stage)
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}, player

    def says(self, name, kind, cases, how=stages.Failed):
        for fault, words in cases:
            with self.subTest(fault), self.assertRaisesRegex(how, words): self.runs(name, kind, fault)

    def test_a_scan_brings_the_words_for_a_while(self):
        facts, _ = self.runs("sensorwords", NewsPlayer)
        self.assertEqual([facts["words"][switch]["came"] for switch in "01"], [False, True])
        self.assertAlmostEqual(facts["words"]["1"]["lasted"], 8, delta=1)

    def test_words_that_do_not_come_or_go_as_they_should_fail(self):
        self.says("sensorwords", NewsPlayer, (("never", "marks are up after a scan"), ("always", "with the switch off a scan brings no words"),
                                              ("blind", "drawn over the view"), ("ear", "without the ear"), ("stay", "with the switch off|go by themselves")))

    def test_a_name_has_to_stand_over_the_piece(self):
        facts, player = self.runs("sensorwords", NewsPlayer)
        self.assertGreater(facts["name"]["points"], 500)
        self.assertGreaterEqual(facts["name"]["piece"][1], 1.8)
        self.assertGreater(self.runs("sensorwords", NewsPlayer, "short")[0]["name"]["piece"][1], .9)
        self.assertTrue(player.idea, "the switch is on again")
        self.says("sensorwords", NewsPlayer, (("nameless", "something is written over the piece"),))
        self.says("sensorwords", NewsPlayer, (("restless", "changes too much"),), stages.Unknown)
        self.says("sensorwords", NewsPlayer, (("bare", "no free piece is near"), ("stuck-foot", "no free piece lies ahead")), stages.Broken)

    def test_only_what_stands_at_the_distance_of_the_interface_counts_as_written(self):
        from PIL import Image, ImageDraw
        folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, folder, True)
        lens = {"left": {"l": -54, "r": 44, "u": 55, "d": -55}, "right": {"l": -44, "r": 54, "u": 55, "d": -55}}
        record = {"views": [{"eye": eye, "fovDeg": lens[eye]} for eye in lens], "derived": {"ipdM": .063}}
        tan = lambda degrees: math.tan(math.radians(degrees))
        for name, metres, ways in ("nothing", None, 1), ("words", 5, 1), ("dots", 2.2, 1), ("one eye", 5, 0):
            for eye, side in ("left", -1), ("right", 1):
                picture = Image.new("RGB", (2064, 2208), (150, 160, 170))
                if metres and (ways or side < 0):
                    draw = ImageDraw.Draw(picture)
                    for n in range(-12, 12):  # upright strokes of three points, as letters have
                        x = (n / 36 - side * .0315 / metres - tan(lens[eye]["l"])) / (tan(lens[eye]["r"]) - tan(lens[eye]["l"])) * 2064
                        draw.rectangle((x, 900, x + 2, 912), (240, 240, 240))
                picture.save(folder / f"{name}_{eye}.png")
        counts = {name: news_trial.written(folder, name, "nothing", record) for name in ("nothing", "words", "dots", "one eye")}
        self.assertGreater(counts["words"], 5 * news_trial.WRITTEN)
        self.assertEqual((counts["nothing"], counts["dots"], counts["one eye"]), (0, 0, 0), counts)

    def test_a_notice_shows_in_the_corner_and_the_setting_turns_it_off(self):
        facts, player = self.runs("noticecorner", NewsPlayer)
        self.assertEqual([facts["corner"][place]["up"] for place in ("on", "ordinary", "important", "off", "on again")], [True, False, True, False, True])
        self.assertTrue(facts["corner"]["ordinary"]["over"], "an ordinary one leaves the line all the same")
        self.assertEqual(player.notes, 2, "all of them show again")
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_corner_that_is_wrong_fails(self):
        self.says("noticecorner", NewsPlayer, (("hidden", "drawn in the corner"), ("stuck", "shown to its end"), ("loud", "with the setting off"),
                                               ("ghost", "with the setting off|corner is empty|ordinary one"), ("chatty", "ordinary one")))
        with self.assertRaisesRegex(stages.Unknown, "no notice is there"): self.runs("noticecorner", NewsPlayer, kept=0)

    def test_a_notice_waits_for_an_aimed_gun(self):
        facts, player = self.runs("noticeaim", NewsPlayer)
        self.assertEqual(facts["aimed"], {"early": False, "ran_out_unseen": False, "up": True, "over": True})
        self.assertFalse(player.aims, "the gun is down again")
        self.says("noticeaim", NewsPlayer, (("wasted", "waits while the gun"), ("lost", "once the gun is down"), ("hidden", "once the gun is down")))

    def test_three_deaths_and_three_ways_back(self):
        facts, player = self.runs("waythrice", MortalPlayer)
        self.assertEqual((player.deaths, len(facts["deaths"])), (3, 3))
        self.assertTrue(all(0 < row["dark_s"] < 11 for row in facts["deaths"]), facts["deaths"])
        self.assertTrue(all(row["dark"][0] < row["dark"][1] and row["panel"][0][0] == 0 or n == 0 for n, row in enumerate(facts["deaths"])), facts["deaths"])
        self.assertEqual(len({id(row["told"]) for row in facts["deaths"]}), 3, "what one return told is not lost to the next")

    def test_a_third_death_without_a_good_end_fails(self):
        self.says("waythrice", MortalPlayer, (("third", "is back in his body"), ("slow", "each dark lasts less"), ("shut", "the game's menu after the third")))

    def test_his_body_stays_while_he_is_near_and_out_of_it(self):
        facts, _ = self.runs("bodystays", MortalPlayer)
        self.assertGreater(facts["body_kept"][-1], 0)

    def test_a_way_back_without_the_marks_or_the_light_fails(self):
        self.says("bodystays", MortalPlayer, (("unmarked", "laid over both eyes"), ("unlit", "light that breathes")))

    def test_a_body_that_is_held_later_too_is_told(self):
        self.says("bodystays", MortalPlayer, (("always", "as it always does"),))

    def test_the_dark_is_seen_even_if_he_never_came_near_his_body(self):
        facts, player = self.runs("bodystays", MortalPlayer, "far")
        self.assertEqual(set(facts["body_kept"]), {0})
        self.assertIn(mock.call("dark", full=True), player.stage.picture.call_args_list)


if __name__ == "__main__":
    unittest.main()
