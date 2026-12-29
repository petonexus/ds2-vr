"""Leaving menus, including a System page without the map. Use only a fake pad and a synthetic session."""
import json
import sys
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
import owner
import scenes
import session
import stage
import trial
from commands import game
from owner_kit import Child, Fixture
from test_scenes import Clock
from test_switching import Terminal


class LeavePages(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        self.enterContext(patch.object(scenes, "time", self.clock))
        self.said = []

    def test_leaving_closes_the_terminals_pages_with_b_and_nothing_else(self):
        for state, depth in (("map", 1), ("cargo", 2), ("system", 2), ("list", 3), ("entry", 3)):
            fake = Terminal(self.clock)
            fake.move(state)
            result = scenes.leave(fake.ask, self.said.append, self.clock.now + 60)
            self.assertEqual([b for _, b, _ in fake.presses], ["b"] * depth, state)
            self.assertEqual((fake.state, fake.forbidden, result["presses"]), ("world", [], depth))

    def test_leaving_a_free_world_presses_nothing(self):
        fake = Terminal(self.clock)
        scenes.leave(fake.ask, self.said.append, self.clock.now + 60)
        self.assertEqual(fake.presses, [])

    def test_leaving_answers_a_page_nobody_named_as_the_notice_and_gives_up_when_it_stays(self):
        fake = Terminal(self.clock)
        fake.move("odd")
        with self.assertRaisesRegex(machine.Failed, r"page 55 ignored 5 presses"):
            scenes.leave(fake.ask, self.said.append, self.clock.now + 60)
        self.assertEqual({b for _, b, _ in fake.presses}, {"a"})
        self.assertEqual(fake.forbidden, [])

    def test_a_page_that_ignores_b_stops_the_leaving_and_the_failure_says_what_was_pressed_and_never_an_a(self):
        fake = Terminal(self.clock, stuck_entry=True)  # the pages 25 and 27 on the map, and B does nothing
        fake.move("entry")
        with self.assertRaisesRegex(machine.Failed, r"page 27 ignored 5 presses \(5 in all, B B B B B\): not pressing more"):
            scenes.leave(fake.ask, self.said.append, self.clock.now + 60)
        self.assertEqual([b for _, b, _ in fake.presses], ["b"] * scenes.TRIES)
        self.assertEqual((fake.forbidden, fake.bad), ([], []))

    def test_what_was_pressed_is_remembered_only_while_the_same_stack_stands(self):
        page = scenes.Page()
        page.see((2, 16, 28, 25, 27), 0.0)
        page.pressed(1.0, "b")
        page.pressed(2.5, "b")
        self.assertEqual((page.tries, page.sent), (2, ["B", "B"]))
        page.see((2, 16, 28, 25, 27), 3.0)  # the same stack, looked at again
        self.assertEqual(page.sent, ["B", "B"])
        page.see((2, 16, 28, 25), 4.0)
        page.pressed(5.0, "b")
        self.assertEqual((page.tries, page.sent), (1, ["B"]))


class Standalone(Terminal):
    PAGES = {**Terminal.PAGES, "odd": (19,), "isolated_list": (19, 18)}

    def __init__(self, clock):
        super().__init__(clock, start_leads_to="odd")
        self.after_back = "world"

    def press(self, button):
        if self.state == "isolated_list" and button == "b":
            self.presses.append((self.clock.now, button, self.state))
            self.move("odd")
        elif self.state == "odd" and button == "b":
            self.presses.append((self.clock.now, button, self.state))
            self.move(self.after_back)
        else:
            super().press(button)

    @property
    def buttons(self):
        return [button for _, button, _ in self.presses]


class NoMap(Fixture):
    def setUp(self):
        super().setUp()
        self.clock = Clock()
        self.clock.now = time.monotonic()
        self.fake = Standalone(self.clock)
        self.enterContext(patch.object(scenes, "time", self.clock))
        self.enterContext(patch.object(scenes, "load", return_value="fixture"))
        self.enterContext(patch.object(scenes, "manual_saves", return_value={}))
        self.enterContext(patch.object(scenes, "slot_in_list", return_value=(0, 0)))
        self.owner = self.make("fixture")
        self.owner.run = self.lab / "run"
        self.owner.asker = lambda child: self.fake.ask

    def last_start(self):
        """For what follows the last Start: this walk has only one."""
        self.enterContext(patch.object(scenes, "STARTS", 1))

    def opens_the_map_after(self, starts):
        """Start shows System alone this many times before it opens the map."""
        self.enterContext(patch.object(scenes, "check_place", return_value=None))
        press = self.fake.press

        def change(button):
            if button == "start":
                self.fake.start_leads_to = "odd" if self.fake.buttons.count("start") < starts else "map"
            press(button)

        self.fake.press = change

    def travel(self):
        return scenes.travel("fixture", self.lab, self.fake.ask, self.said.append, self.clock.now + 300)

    def test_an_open_system_page_never_becomes_a_notice_or_an_invitation_to_retry_start(self):
        self.fake.move("odd")
        with self.assertRaises(scenes.NoMap):
            self.travel()
        self.assertEqual(self.fake.buttons, [])

    def test_standalone_system_is_never_the_notice_after_a_load(self):
        self.assertIsNone(scenes.answer((19,), seen=True))
        self.fake.move("odd")
        with self.assertRaises(scenes.NoMap):
            scenes.drive(self.fake.ask, self.said.append, self.clock.now + 30, True, 0, scenes.Pad(self.fake.ask))
        self.assertEqual(self.fake.buttons, [])

    def test_cleanup_can_back_out_of_the_isolated_list_then_system(self):
        self.fake.move("isolated_list")
        result = scenes.leave(self.fake.ask, self.said.append, self.clock.now + 30)
        self.assertTrue(result["ok"])
        self.assertEqual(result["presses"], 2)
        self.assertEqual([press[1:] for press in self.fake.presses], [("b", "isolated_list"), ("b", "odd")])

    def test_cleanup_never_repeats_back_on_system_after_leaving_the_list(self):
        self.fake.move("isolated_list")
        self.fake.after_back = "odd"
        with self.assertRaisesRegex(scenes.NoMap, r"after one B on \[19\]"):
            scenes.leave(self.fake.ask, self.said.append, self.clock.now + 30)
        self.assertEqual([press[1:] for press in self.fake.presses], [("b", "isolated_list"), ("b", "odd")])

    def test_system_only_cleanup_does_not_press_the_nested_list(self):
        self.fake.move("isolated_list")
        with self.assertRaises(scenes.NoMap):
            scenes.leave(self.fake.ask, self.said.append, self.clock.now + 30, system_only=True)
        self.assertEqual(self.fake.buttons, [])

    def test_cleanup_reports_that_no_back_was_sent_after_unrelated_input(self):
        self.fake.move("notice")
        press = self.fake.press

        def opens_system(button):
            press(button)
            self.fake.move("odd")

        self.fake.press = opens_system
        with self.assertRaisesRegex(scenes.NoMap, r"No B sent on \[19\]"):
            scenes.leave(self.fake.ask, self.said.append, self.clock.now + 30)
        self.assertEqual(self.fake.buttons, ["a"])

    def test_opening_timeout_remembers_the_stack_even_when_its_transition_is_unfinished(self):
        menu = self.fake.menu
        self.fake.menu = lambda: dict(menu(), ready=self.fake.state != "odd")
        with self.assertRaisesRegex(scenes.NoMap, r"after Start.*\[19\]"):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start"])

    def test_an_unreadable_last_sample_cannot_erase_the_observed_system_page(self):
        menu = self.fake.menu

        def sample():
            if self.fake.state == "odd" and self.clock.now - self.fake.since >= 5:
                return {"ok": True, "known": False}
            return menu()

        self.fake.menu = sample
        with self.assertRaisesRegex(scenes.NoMap, r"after Start.*\[19\].*final pages=None"):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start"])

    def test_a_start_that_shows_system_alone_is_backed_out_of_and_pressed_again_until_the_map_opens(self):
        self.opens_the_map_after(2)
        self.assertTrue(self.travel()["ok"])
        self.assertEqual(self.fake.loaded, (1, 0))
        self.assertEqual(self.fake.buttons[:6], ["start", "b", "start", "b", "start", "left"])
        self.assertEqual([button for _, button, state in self.fake.presses if state == "odd"], ["b", "b"])
        times = [when for when, _, _ in self.fake.presses[:5]]
        for back, start in ((1, 2), (3, 4)):  # the world was free for a while before the next Start
            self.assertGreaterEqual(times[start] - times[back], scenes.QUIET)

    def test_three_starts_that_show_system_alone_end_the_walk_with_no_slower_try(self):
        with self.assertRaisesRegex(scenes.NoMap, r"after Start.*\[19\]"):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start", "b", "start", "b", "start"])
        self.assertIsNone(self.fake.loaded)

    def test_a_back_that_system_alone_ignores_ends_the_walk_with_both_reasons(self):
        self.fake.after_back = "odd"
        with self.assertRaisesRegex(scenes.NoMap, r"after Start.*without the map.*after one B on \[19\]"):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start", "b"])

    def test_the_owner_keeps_the_game_for_the_next_in_line_and_opens_it_again_when_that_fails_too(self):
        def ask_for(scene, mark):
            (self.lab / "scene.json").write_text(json.dumps({"scene": scene, "asked": mark}))
            return self.owner.observe(Child(), {}, {"running": True, "frames": 2})

        self.owner.ready, self.owner.scene = 1, None
        self.assertTrue(ask_for("fixture", "one"))
        left = json.loads((self.lab / "session.json").read_text())
        self.assertEqual((left["state"], left["scene"], left["refused"]["asked"], self.fake.state), ("ready", "", "one", "world"))
        self.assertEqual(self.fake.buttons, ["start", "b"] * 3)
        with self.assertRaisesRegex(owner.Ended, "without the map.*it opens again"):
            ask_for("fixture", "two")
        self.assertEqual(self.fake.buttons, ["start", "b"] * 3 + ["start"])  # one more try, and not three

    def test_the_next_in_line_gets_its_scene_when_start_opens_the_map_again(self):
        self.opens_the_map_after(3)
        self.assertIsNotNone(self.owner.go("fixture", self.fake.ask))
        self.assertIsNone(self.owner.go("fixture", self.fake.ask))
        self.assertEqual((self.fake.loaded, self.owner.lost), ((1, 0), False))

    def test_an_unconfirmed_start_that_opens_system_cannot_trigger_another_start(self):
        ask = self.fake.ask

        def missed(*words):
            reply = ask(*words)
            if words == ("pad", "status") and self.fake.state == "opening":
                reply["buttons"] = 0
            return reply

        self.fake.ask = missed
        with self.assertRaises(scenes.NoMap):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start"])

    def restore(self, after_forget=None, *, moved=True):
        """Run the actual scene reload, including the owner's acknowledgement of the unknown scene."""
        self.owner.ready = 1
        self.owner.publish("ready")
        self.fake.vr_on = True
        reload = game.scene_again(self.settings, "fixture", self.owner.run)
        case = stage.Stage(1, self.lab, self.lab, self.lab / "fixture.dll", reload=reload)
        case.neutral = lambda: None
        case.moved_away = lambda: moved

        def ask(*words, **options):
            reply = self.fake.ask(*words)
            if words in (("vr", "status"), ("vr", "off")):
                reply["state"] = "eyes" if self.fake.vr_on else "off"
            return reply

        def acknowledge(_):
            self.assertEqual(self.owner.requested(), "")
            self.owner.observe(Child(), {}, {"running": True, "frames": 2})
            if after_forget:
                self.fake.move(after_forget)

        case.ask = ask
        with patch.object(session, "time", SimpleNamespace(monotonic=self.clock.monotonic, sleep=acknowledge)), \
                patch.object(stage, "time", self.clock), patch.object(game, "time", self.clock):
            problems = case.leave()
        self.assertIsNone(self.owner.scene)
        self.assertEqual(json.loads((self.lab / "session.json").read_text())["scene"], "")
        self.assertTrue(any(p.startswith("the scene:") and "without the map" in p for p in problems), problems)
        return problems

    def test_unresolved_system_invalidates_the_scene_even_without_movement(self):
        self.fake.move("odd")
        self.fake.after_back = "odd"
        problems = self.restore(moved=False)
        self.assertEqual(self.fake.buttons, ["b"])
        self.assertTrue(any("after one B" in problem for problem in problems), problems)

    def test_a_system_page_appearing_during_connection_cannot_receive_start(self):
        self.fake.queue = [(0.6, "odd")]
        with self.assertRaises(scenes.NoMap):
            self.travel()
        self.assertEqual(self.fake.buttons, [])

    def test_a_change_during_the_final_pad_refresh_cancels_the_cleanup_back(self):
        self.last_start()
        ask = self.fake.ask
        linked = checked = changed_page = False

        def changed(*words):
            nonlocal linked, checked, changed_page
            reply = ask(*words)
            if self.owner.scene is None and words == ("pad", "status") and reply["connected"]:
                linked = True
            elif linked and words == ("menu",) and not checked:
                checked = True
                self.clock.sleep(4.1)  # make the next press refresh the controller
            elif checked and words[:2] == ("pad", "hold"):
                changed_page = True
                self.fake.move("notice")
            return reply

        self.fake.ask = changed
        self.restore()
        self.assertTrue(changed_page)
        self.assertEqual(self.fake.buttons, ["start"])

    def test_a_system_page_appearing_during_the_wheel_delay_cannot_receive_a_selection(self):
        self.fake.start_leads_to = "map"
        advance = self.fake.advance

        def change():
            advance()
            if self.fake.state == "map" and self.fake.wheel:
                self.fake.move("odd")

        self.fake.advance = change
        with self.assertRaises(scenes.NoMap):
            self.travel()
        self.assertEqual(self.fake.buttons, ["start", "left"])

    def test_a_system_page_already_open_during_cleanup_cannot_start_another_walk(self):
        self.fake.move("odd")
        problems = self.restore()
        self.assertEqual(self.fake.buttons, ["b"])
        self.assertEqual(trial.conclude(None, [], problems, [{"ok": True}])[0], "passed")

    def test_a_back_ignored_before_the_reload_is_never_repeated(self):
        self.fake.move("odd")
        self.fake.after_back = "odd"
        problems = self.restore()
        self.assertEqual(self.fake.buttons, ["b"])
        self.assertEqual(trial.conclude(None, [], problems, [{"ok": True}])[0], "broken")

    def test_a_notice_after_initial_back_cannot_be_selected_by_reload(self):
        self.fake.move("odd")
        self.fake.after_back = "notice"
        self.restore()
        self.assertEqual(self.fake.buttons, ["b"])

    def test_a_transient_system_page_at_cleanup_cannot_turn_into_a_notice_press(self):
        self.fake.move("odd")
        menu = self.fake.menu

        def changed():
            result = menu()
            if self.fake.state == "odd":
                self.fake.move("notice")
                result["ready"] = False
            return result

        self.fake.menu = changed
        self.restore()
        self.assertEqual(self.fake.buttons, [])

    def test_an_unsettled_system_page_during_cleanup_disables_selection(self):
        self.fake.move("notice")
        menu = self.fake.menu
        samples = iter(["notice", "odd", "notice"])

        def changing():
            if state := next(samples, None):
                self.fake.move(state)
            return dict(menu(), ready=self.fake.state != "odd")

        self.fake.menu = changing
        self.restore()
        self.assertEqual(self.fake.buttons, [])

    def test_second_attempt_keeps_the_first_failure_and_elapsed_time_in_the_trial(self):
        self.last_start()
        self.fake.start_leads_to = "map"
        self.fake.lose_left = scenes.WHEEL
        press = self.fake.press

        def change(button):
            if button == "start" and self.fake.buttons:
                self.fake.start_leads_to = "odd"
            press(button)

        self.fake.press = change
        problems = self.restore()
        self.assertEqual(self.fake.buttons.count("start"), 2)
        self.assertEqual(self.fake.buttons[-2:], ["start", "b"])
        self.assertEqual(len(problems), 1)
        result, _, also = trial.conclude(None, [], problems, [{"ok": True}])
        self.assertEqual(result, "passed")
        self.assertIn("after Start", also[0])
        self.assertIn("pace=1.7", also[0])
        self.assertIn("the wheel did not lead to System in 3 tries", also[0])
        self.assertIn("attempt 1/3 at 0.0 s", also[0])
        self.assertIn("of 300.0 s", also[0])
        second = [stamp for stamp, button, _ in self.fake.presses if button == "start"][1]
        self.assertIn(f"attempt 2/3 at {second - self.fake.t0:.1f} s", also[0])

    def test_a_failure_during_recovery_is_distinct_from_starting_a_second_attempt(self):
        self.fake.vr_on = True
        self.fake.move("odd")
        with self.assertRaises(scenes.NoMap) as caught:
            self.travel()
        self.assertIn("during recovery", str(caught.exception))
        self.assertIn("owns the controller", str(caught.exception))
        self.assertNotIn("attempt 2/3", str(caught.exception))
        self.assertEqual(self.fake.buttons, [])

    def test_a_lost_connection_does_not_erase_the_failure_that_started_recovery(self):
        self.fake.vr_on = True
        ask = self.fake.ask

        def interrupted(*words):
            if words == ("viewpoint", "off"):
                raise stage.Broken("the game did not answer")
            return ask(*words)

        self.fake.ask = interrupted
        with self.assertRaises(stage.Broken) as caught:
            self.travel()
        self.assertIn("did not answer", str(caught.exception))
        self.assertIn("owns the controller", str(caught.exception))
        self.assertEqual(self.fake.buttons, [])

    def test_exhausting_the_existing_attempts_keeps_the_first_reason(self):
        self.fake.start_leads_to = "map"
        self.fake.lose_left = 99
        self.fake.vr_on = True
        with self.assertRaises(machine.Failed) as caught:
            self.travel()
        self.assertIn("the wheel did not lead", str(caught.exception))
        self.assertIn("owns the controller", str(caught.exception))
        self.assertIn("attempt 3/3", str(caught.exception))
        self.assertEqual(self.fake.buttons.count("start"), 2)

    def test_the_end_of_the_trial_does_not_repeat_an_ignored_back(self):
        self.last_start()
        self.fake.after_back = "odd"
        problems = self.restore()
        self.assertEqual(self.fake.buttons, ["start", "b"])
        self.assertIn("B", problems[-1])
        self.assertEqual(trial.conclude(None, [], problems, [{"ok": True}])[0], "broken")

    def test_no_selection_when_the_page_changes_while_the_owner_forgets_the_scene(self):
        self.last_start()
        self.restore(after_forget="notice")
        self.assertEqual(self.fake.buttons, ["start"])

    def test_no_selection_when_a_different_page_appears_after_back(self):
        self.last_start()
        self.fake.after_back = "notice"
        self.restore()
        self.assertEqual(self.fake.buttons, ["start", "b"])

    def test_a_menu_that_closed_during_controller_connection_needs_no_back(self):
        self.last_start()
        ask = self.fake.ask

        def closing(*words):
            if self.fake.state == "odd" and words == ("pad", "status"):
                self.fake.move("world")
            return ask(*words)

        self.fake.ask = closing
        problems = self.restore()
        self.assertEqual(self.fake.buttons, ["start"])
        self.assertEqual(len(problems), 1)

    def test_the_result_distinguishes_the_opening_attempt_from_time_spent_in_cleanup(self):
        self.last_start()
        problems = self.restore()
        self.assertEqual(self.fake.buttons, ["start", "b"])
        self.assertEqual(self.fake.state, "world")
        self.assertEqual(trial.conclude(None, [], problems, [{"ok": True}])[0], "passed")
        self.assertIn("pace=1", problems[0])
        self.assertIn("menu_clear=True", problems[0])
        self.assertIn("ready=True", problems[0])
        self.assertRegex(problems[0], r"Start at \d+\.\d+ s")
        self.assertRegex(problems[0], r"first \[19\] after 1\.[56] s")
