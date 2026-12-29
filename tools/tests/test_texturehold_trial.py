"""lab/trials/texturehold.py over a stand-in game: a game that takes no notice of the number, or never gets its own back, fails it."""
import importlib.util
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools")]
import machine
import scene_trip


class Player:
    def __init__(self, folder, deaf=False, kept=False, stuck=False, wants=5900, restless=False, slow=()):
        self.folder, self.deaf, self.kept, self.stuck, self.wants = Path(folder), deaf, kept, stuck, wants
        self.restless, self.slow = restless, slow
        self.most, self.failed, self.asked = 4500, [], 0

    def store(self):
        return self.wants if self.deaf else min(self.wants, self.most)

    def ask(self, *words):
        if words[0] == "set":
            self.most = int(words[2]) or (4500 if self.kept else 6000)
            return {"ok": True}
        self.asked += 1
        used = 7000 + (6000 if self.stuck else self.store()) + (900 if self.restless and self.asked % 2 else 0)
        return {"pairs_per_second": 20 if self.most in self.slow else 30, "game_memory": {"used_mb": used}, "texture_store": {"most_mb": self.most, "kept_mb": self.store()}}

    def expect(self, right, what):
        if not right:  # the real one ends the trial here too
            raise AssertionError(what)

    def unknown(self, why):
        raise LookupError(why)

    def note(self, **_): pass
    def sim(self, _): pass
    def pause(self, _): pass
    def picture(self, *_, **__): pass
    def neutral(self): pass


def played(**ways):
    spec = importlib.util.spec_from_file_location("texturehold", ROOT / "lab/trials/texturehold.py")
    trial = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(trial)
    with tempfile.TemporaryDirectory() as folder:
        player = Player(folder, **ways)
        try:
            trial.trial(player)
        except AssertionError as why:
            player.failed.append(str(why))
        return player


class TextureHold(unittest.TestCase):
    def test_passes_and_leaves_the_games_number(self):
        player = played()
        self.assertEqual(([], 6000), (player.failed, player.most))

    def test_a_store_that_does_not_shrink_fails(self):
        self.assertEqual(["the game keeps no more than it is given"], played(deaf=True).failed)

    def test_a_number_that_never_comes_back_fails(self):
        self.assertEqual(["the cap follows the number, and the game's own comes back"], played(kept=True).failed)

    def test_room_that_the_card_does_not_get_back_fails(self):
        self.assertEqual(["what the store lets go comes back to the card"], played(stuck=True).failed)

    def test_slow_seconds_count_only_beyond_what_the_games_own_number_has(self):
        what = "no more slow seconds than with the game's own number"
        self.assertEqual([what], played(slow=(4500,)).failed)
        self.assertEqual([], played(slow=(4500, 6000)).failed)

    def test_it_tells_nothing_where_nothing_had_to_go_or_the_card_never_stood_still(self):
        with self.assertRaisesRegex(LookupError, "nothing had to go"):
            played(wants=4400)
        with self.assertRaisesRegex(LookupError, "did not stand still"):
            played(restless=True)

    def test_goes_to_the_places_first(self):
        went = []
        with mock.patch.dict(os.environ, DS2VR_TRIAL_VISIT="vehicle,flock"), mock.patch.object(scene_trip, "trip", lambda stage, name: went.append(name)):
            self.assertEqual([], played().failed)
        self.assertEqual(["vehicle", "flock"], went)


class Trip(unittest.TestCase):
    def gone(self, folder, busy, patience=15, travel=None, eyes=None):
        """A trip in a game whose first person stays on for `busy` questions. What was done, in order."""
        run, order = Path(folder) / "evidence/game/run", []
        (run / "profile/Documents/copy").mkdir(parents=True)
        stage, asked = mock.Mock(folder=run / "trials/001-x"), iter([True] * busy)
        stage.ask.side_effect = lambda *words, **_: order.append(words) if words == ("vr", "off") else {"on": False, "first_person": next(asked, False)} if words[0] == "vr" else {}
        stage.eyes.side_effect = eyes or (lambda: order.append("eyes"))
        stage.note.side_effect = lambda **facts: order.append(facts)
        stage.broken.side_effect = Player.unknown.__get__(stage)  # raises with the words it is given
        with mock.patch.multiple(scene_trip.scenes, load=lambda lab, name: (lab, name), look=lambda ask: ({"pages": []}, True), pages_of=lambda menu: (),
                                 travel=travel or (lambda scene, copy, *_: order.append((scene[1], copy.name)))):
            scene_trip.trip(stage, "flock", patience)
        return order

    def test_leaves_vr_waits_for_the_way_and_comes_back_into_both_eyes(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual([("vr", "off"), ("flock", "copy"), "eyes"], self.gone(folder, busy=3))

    def test_a_way_that_never_gets_free_is_said_and_nothing_is_loaded(self):
        with tempfile.TemporaryDirectory() as folder, self.assertRaisesRegex(LookupError, "way to flock is not free .* first person True"):
            self.gone(folder, busy=10 ** 6, patience=.01)

    def test_a_place_that_could_not_be_checked_is_noted_and_the_trial_goes_on_when_both_eyes_are_back(self):
        unseen = mock.Mock(side_effect=machine.Failed("the game does not say where its camera stands"))
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual([("vr", "off"), {"trip_flock": "the game does not say where its camera stands"}, "eyes"], self.gone(folder, busy=0, travel=unseen))

    def test_a_load_that_failed_with_no_eyes_after_it_says_why_the_load_failed(self):
        with tempfile.TemporaryDirectory() as folder, self.assertRaisesRegex(machine.Failed, "the menu was lost"):
            self.gone(folder, busy=0, travel=mock.Mock(side_effect=machine.Failed("the menu was lost")), eyes=mock.Mock(side_effect=RuntimeError("no eyes")))
        with tempfile.TemporaryDirectory() as folder, self.assertRaisesRegex(RuntimeError, "no eyes"):
            self.gone(folder, busy=0, eyes=mock.Mock(side_effect=RuntimeError("no eyes")))

    def test_a_load_that_fails_is_told_as_it_was_and_what_was_read_is_kept(self):
        def lost(*_):
            raise RuntimeError("the menu was lost")
        with mock.patch.dict(os.environ, DS2VR_TRIAL_VISIT="flock"), mock.patch.object(scene_trip, "trip", lost), \
             mock.patch.object(Player, "neutral", side_effect=AssertionError("no simulator")), self.assertRaisesRegex(RuntimeError, "menu was lost"):
            played()


if __name__ == "__main__":
    unittest.main()
