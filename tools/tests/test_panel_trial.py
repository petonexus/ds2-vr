"""The panel trial against the fake game: what it proves, and the broken panels it must catch."""
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage as stages
import trial


class Panel(unittest.TestCase):
    AT_REST = (stages.REST["l"], stages.REST["r"])

    def failed(self, why, player=None, **how):
        player = player or Player()
        for name, value in how.items():
            setattr(player.panel, name, value)
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("panel")(player.stage)
        return player

    @staticmethod
    def answering(plain=None, **fields):
        """A game whose panel, asked a plain `panel`, says `plain`, or what it would say with these fields changed."""
        player = Player()
        real = player.panel.answer
        player.panel.answer = lambda words: real(words) if words else plain or {**real(words), **fields}
        return player

    def test_the_game_is_left_with_the_fit_as_found_the_mark_in_the_file_and_the_hands_at_rest(self):
        player = Player()
        trial.load("panel")(player.stage)
        marks = [item["mark"] for item in json.loads((player.stage.folder / "checklist.json").read_text(encoding="utf-8"))["items"]]
        self.assertEqual(marks, ["ok", None])
        self.assertEqual((player.panel.fit, player.panel.open, player.panel.trim), (player.panel.FIT, False, (-40.0, 0.0)))
        self.assertEqual((player.open, player.shown, player.hands), (False, "eyes", self.AT_REST))

    def test_the_group_of_settings_that_the_player_left_on_view_is_no_fault(self):
        player = Player()
        player.panel.group = 3
        trial.load("panel")(player.stage)
        self.assertEqual(player.panel.fit, player.panel.FIT)

    def test_every_way_of_going_wrong_is_the_mods_fault(self):
        self.failed("the right ray hovers setting.1.more", tilt=10)
        self.failed("the right ray hovers setting.1.more", trim=(0.0, 0.0))  # a ray from the grip, which ignores the aim trim
        self.failed("while setting.1.more is held", on_press=True)
        self.failed("the panel is open on a short press and the game's menu is shut", both_open=True)
        self.failed("the item is marked on the panel and in the file", unwritten=True)
        self.failed("B closes the panel", stays=True)
        self.failed("a held press opens the game's own menu and a short one closes it: screen", eager=True)

    def test_a_panel_that_is_not_drawn_has_no_pointer_or_answers_no_is_the_mods_fault(self):
        self.failed("while setting.1.more is held the panel is drawn", self.answering(frames=0))
        self.failed("the right ray hovers setting.1.more with the pointer on the panel", self.answering(pointer=None))
        self.failed("the panel is open on a short press", self.answering({"ok": False, "why": "no panel"}))

    def test_a_mod_that_does_not_know_the_panel_or_whose_clicks_do_nothing_is_the_mods_fault(self):
        for why, patch in (("the panel takes the checklist", {"answer": lambda words: {"ok": False, "why": "unknown command"}}),
                           ("the turn rises by 15", {"act": lambda name: None})):
            player = Player()
            with mock.patch.multiple(player.panel, **patch), self.assertRaisesRegex(stages.Failed, why):
                trial.load("panel")(player.stage)

    def test_an_item_that_moves_is_followed_and_one_that_stays_is_not_aimed_at_again(self):
        player, places, late = Player(), [], []
        asked = iter([True])  # the trial first asks whether its setting is on view
        real = player.panel.answer

        def answer(words):
            reply = real(words)
            if words[:1] == ("where",) and not next(asked, None):
                places.append(words)
                if len(places) == 1:  # the first place it gives is a little off, as of a tab that fades in
                    reply = {**reply, "at": [reply["at"][0] + 0.2, *reply["at"][1:]]}
            elif not words and len(places) == 2 and not late:  # and the mod hovers the true place one poll late
                late.append(words)
                reply = {**reply, "hovered": ""}
            return reply
        player.panel.answer = answer
        player.stage.until.side_effect = lambda what, test, seconds: next(filter(None, (test() for _ in range(3))), None)
        trial.load("panel")(player.stage)
        self.assertEqual((len(places), player.stage.point.call_count), (7, 6))  # five clicks, the first read three times and aimed at twice

    def test_a_trial_that_fails_leaves_the_panel_shut_the_fit_as_found_and_the_hands_at_rest(self):
        for how in ({"tilt": 10}, {"stays": True}, {"eager": True}, {"unwritten": True}):  # the last fails with the turn raised by a click
            player = self.failed("", **how)
            self.assertEqual((player.panel.open, player.panel.fit, player.hands), (False, player.panel.FIT, self.AT_REST), how)

    def test_a_step_of_the_cleanup_that_fails_neither_stops_the_rest_nor_hides_the_failure(self):
        for step in ("close", "set"):
            player = Player()

            def answer(words, step=step, real=player.panel.answer):
                if words[:1] == (step,):
                    raise OSError("the pipe is gone")
                return real(words)
            player.panel.answer = answer
            self.failed("the item is marked on the panel", player, unwritten=True)
            self.assertEqual((player.hands, player.panel.open, player.panel.fit == player.panel.FIT),
                             (self.AT_REST, step == "close", step == "close"), step)


if __name__ == "__main__":
    unittest.main()
