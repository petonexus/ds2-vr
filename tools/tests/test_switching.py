"""`switch` and `travel` against the scripted terminal: the game's menus as the coordinator read them, page by page."""
import json
import os
import re
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
import saves
import scenes
import survey
import wheel
from test_scenes import ACCOUNT, CLOSED, NOTICE, ODD, TIME, Clock, Game, Lab


class Terminal(Game):
    """The game's terminal as the coordinator read it: Start opens the map, Left opens the wheel (the same pages), Up
    wraps to System, A goes there, and a wheel that was not open leads to cargo management instead. When Up was not read
    (`lose_up`) A opens the entry the wheel stands on, with the pages 25 and 27 over the map, as on 2026-12-18; each B closes
    one of them, or none when `stuck_entry`, as 27 did twice that day. The wheel is the ring of wheel.ENTRIES and stands on
    `marked`: it opens where it was left, and a load puts it back on the entry after System. After a load the notice comes `notice_late` seconds
    after the recap is closed. With `early` the camera stands at that place for `early_for` seconds after the load ends and
    then at the save's own, as the game did on 2026-12-18. The load list has tabs, a cursor, and a question with Cancel selected. It
    records what was loaded and any X or Y.

    System has three entries, Save, Load most recent and Load, with the cursor at the top each time it opens (`lose_system_down`:
    that many Downs are read and do nothing). Given `copy`, the private copy of the saves, the list shows its manual saves
    newest first, `loaded_file` says which was loaded, and Save opens a list with the pages of the load list in which the game
    makes a save in the copy: after the question (`saving="question"`), at once on the A that picks a row (`"row"`), or after
    a page of its own over the list (`"page"`, number 31), which the load list never shows."""

    PAGES = {"map": (2, 16, 28), "cargo": (2, 16, 28, 5), "system": (2, 16, 28, 19), "list": (2, 16, 28, 19, 18),
             "ask": (2, 16, 28, 19, 18, 31), "opening": (), "odd": (ODD,)}
    ORIGINAL = ("manualsave10", "manualsave2", "manualsave1", "manualsave0")  # the list of the synthetic backup, newest first

    def __init__(self, clock, lose_left=0, start_leads_to=None, lose_up=0, entry=(25, 27), stuck_entry=False, lose_down=0,
                 copy=None, lose_system_down=0, saving="question", unread_down=0, notice_late=2.0, early=None,
                 early_for=0.0, marked=None, deaf=(), **settings):
        settings.setdefault("notices", 0)
        settings.setdefault("load", 19.0)
        self.loaded = self.early = None  # `where` is asked by the first of the game's own lines
        super().__init__(clock, **settings)
        self.state = "world"
        self.lose_left, self.start_leads_to, self.lose_up, self.lose_down = lose_left, start_leads_to, lose_up, lose_down
        self.entry, self.above, self.stuck_entry = entry, list(entry), stuck_entry  # above: the pages on the map in `entry`
        self.marked = marked if marked is not None else wheel.ENTRIES.index(entry[0]) if lose_up else len(wheel.ENTRIES) - 1
        self.deaf = deaf  # what the wheel reads and does not follow
        self.wheel = self.question = self.chosen = False
        self.cursor = self.menu_cursor = self.tab = 0
        self.loaded, self.forbidden, self.bad = None, [], []
        self.copy, self.lose_system_down, self.saving, self.unread_down = copy, lose_system_down, saving, unread_down
        self.mode, self.loaded_file, self.made = "load", None, []  # made: the saves the game wrote into the copy
        self.notice_late, self.early, self.early_for, self.ended = notice_late, early, early_for, 0.0

    def ask(self, *words):
        if words[:2] == ("pad", "down") and len(words) == 3 and self.unread_down:
            self.unread_down -= 1  # the host takes the press, the game never polls it, and `pad status` shows no button
            self.advance()
            return {"ok": True}
        return super().ask(*words)

    def rows(self):
        """The manual saves of the copy, newest first, as the list shows them."""
        found = [(path.stat().st_mtime_ns, path.name) for path in Path(self.copy).glob("*/manualsave*.dat")]
        return [name for _, name in sorted(found, reverse=True)]

    def save(self):
        """What the game does when it saves: a new manual save in the copy, newer than every other."""
        folder = next(Path(self.copy).glob("*/manualsave*.dat")).parent
        number = 1 + max(int(re.search(r"\d+", path.name)[0]) for path in folder.glob("manualsave*.dat"))
        path = folder / f"manualsave{number}.dat"
        path.write_bytes(b"made by the game")
        stamp = TIME + 10**12 + len(self.made)
        os.utime(path, ns=(stamp, stamp))
        self.made.append(path.name)

    def where(self):
        """Each save of the list stands in a place of its own, a kilometre from the next; the game starts in the one that
        Continue chose, which is none of them."""
        if self.loaded is None:
            return super().where()
        if self.early and self.clock.now - self.ended < self.early_for:
            return self.early
        if self.copy is None:
            return (1000.0 * self.loaded[1], 100.0 * self.loaded[0], 0.0)
        stem = (self.loaded_file or "")[:-4]  # by the file, so that a list that moved shows in the place
        return (1000.0 * (self.ORIGINAL.index(stem) if stem in self.ORIGINAL else 99), 100.0 * self.loaded[0], 0.0)

    def pages(self):
        if self.state == "entry":
            return (*self.PAGES["map"], *self.above)
        return self.PAGES[self.state] if self.state in self.PAGES else super().pages()

    def advance(self):
        if self.state == "opening" and self.clock.now - self.since >= 1.5:
            self.move(self.start_leads_to or "map")
        elif self.state == "loading" and self.clock.now - self.since >= self.load:
            self.queue = [(1.0, "recap"), (self.notice_late, "notice")]  # as after a real load
            self.ended = self.clock.now
            self.marked = len(wheel.ENTRIES) - 1
            self.move("world")
        else:
            super().advance()

    def press(self, button):
        if button in ("x", "y"):
            self.forbidden.append(button)
        state = self.state
        if state in Game.ALLOWED or state == "pause":
            return super().press(button)
        self.presses.append((self.clock.now, button, state))
        if state == "world" and button == "start":
            self.move("opening")
        elif state == "map":
            if button == "left":
                if self.clock.now - self.since < 1.2:
                    pass  # the pages are there, and the terminal is still unfolding: it takes no press
                elif self.lose_left:
                    self.lose_left -= 1
                else:
                    self.wheel = True
            elif button in ("up", "down") and self.wheel:
                if self.lose_up:
                    self.lose_up -= 1
                elif button not in self.deaf:
                    self.marked = (self.marked + (1 if button == "up" else -1)) % len(wheel.ENTRIES)
            elif button == "a":
                page = wheel.ENTRIES[self.marked] if self.wheel else scenes.CARGO[-1]
                self.above = list(self.entry) if page == self.entry[0] else [page]
                self.move({19: "system", 5: "cargo"}.get(page, "entry"))
                self.wheel = False
                self.menu_cursor = 0  # each page opens with its cursor at the top
            elif button == "b":
                self.move("world")
        elif state == "entry" and button == "b":
            if not self.stuck_entry:  # the press is read all the same
                self.above.pop()
                self.move("entry" if self.above else "map")
        elif state == "cargo" and button == "b":
            self.move("map")
        elif state == "system" and button == "b":
            self.move("map")
        elif state == "list" and button == "b":
            if self.question:
                self.question = False
            else:
                self.move("system")
        elif state == "system":
            if button == "down":
                if self.lose_system_down:  # read by the game, and the cursor stays where it was
                    self.lose_system_down -= 1
                else:
                    self.menu_cursor += 1
            elif button == "a" and self.menu_cursor in (0, 2):  # Save, Load
                self.mode = "save" if self.menu_cursor == 0 else "load"
                self.tab = self.cursor = 0
                self.question = self.chosen = False
                self.move("list")
            elif button == "a" and self.menu_cursor == 1:  # Load most recent
                self.loaded, self.loaded_file = (0, 0), self.rows()[0] if self.copy else None
                self.move("loading")
            else:
                self.bad.append((button, state))
        elif state == "ask" and button == "a":
            self.save()
            self.move("list")
        elif state == "ask" and button == "b":
            self.move("list")
        elif state == "list":
            saving = self.mode == "save"
            if button == "rb":
                self.tab, self.cursor = 1, 0
            elif button == "down" and not self.question:
                if self.lose_down:  # read by the game, and the cursor stays where it was
                    self.lose_down -= 1
                else:
                    self.cursor += 1
            elif button == "a" and not self.question:
                if saving and self.saving == "row":
                    self.save()
                elif saving and self.saving == "page":
                    self.move("ask")
                else:
                    self.question, self.chosen = True, False
            elif button == "left" and self.question:
                self.chosen = True
            elif button == "a" and self.question:
                if self.chosen and saving:
                    self.save()
                    self.question = False
                elif self.chosen:
                    self.loaded = (self.tab, self.cursor)
                    self.loaded_file = self.rows()[self.cursor] if self.copy else None
                    self.move("loading")
                else:
                    self.question = False
            else:
                self.bad.append((button, state))
        else:
            self.bad.append((button, state))


class Switching(Lab):
    """switch against the scripted terminal, for scenes made from the synthetic backup."""

    def setUp(self):
        super().setUp()
        self.copy = self.root / "private" / "Example"  # the session's own copy of the saves, as play_home.prepare restores it
        saves.restore(self.backup, self.copy, self.store, CLOSED)
        self.clock = Clock()
        patch = mock.patch.object(scenes, "time", self.clock)
        patch.start()
        self.addCleanup(patch.stop)
        self.said = []

    def switch(self, fake, scene=None, limit=300, **options):
        return scenes.switch(scene or self.scene(paths=("manualsave2",)), self.copy, fake.ask, self.said.append,
                             self.clock.now + limit, **options)

    def review(self, fake):
        """Independent observations of the synthetic game's actual selection, rather than its button reports."""
        def decide(step, row, _):
            if step == "system":
                return fake.menu_cursor == 2
            if step == "manual-tab":
                return fake.mode == "load" and fake.tab == 1
            if step == "slot":
                return fake.cursor == row and not fake.question
            if step == "confirm":
                return fake.cursor == row and fake.question and fake.chosen
            return False
        return decide

    def test_the_rank_is_the_place_in_the_list_of_manual_saves_newest_first(self):
        ranks = {path: scenes.rank(self.scene(path, (path,)), self.copy)
                 for path in ("manualsave10", "manualsave2", "manualsave1", "manualsave0")}
        self.assertEqual(ranks, {"manualsave10": 0, "manualsave2": 1, "manualsave1": 2, "manualsave0": 3})

    def test_the_rank_is_counted_in_the_copy_of_the_session_and_not_in_the_backup(self):
        scene = self.scene(paths=("manualsave2",))
        self.stray_save("manualsave11")
        self.assertEqual(scenes.rank(scene, self.copy), 2)
        self.stray_save("manualsave12")
        self.assertEqual(scenes.rank(scene, self.copy), 3)
        self.write(self.copy, f"{ACCOUNT}/manualsave13.dat", b"older than all", TIME - 10**9)  # below it: no shift
        self.assertEqual(scenes.rank(scene, self.copy), 3)

    def test_the_save_is_found_by_its_content_whatever_it_is_called_now(self):
        scene = self.scene(paths=("manualsave2",))
        os.replace(self.copy / ACCOUNT / "manualsave2.dat", self.copy / ACCOUNT / "manualsave7.dat")  # keeps its time
        self.assertEqual(scenes.rank(scene, self.copy), 1)
        self.write(self.copy, f"{ACCOUNT}/manualsave2.dat", (self.copy / ACCOUNT / "manualsave7.dat").read_bytes(), TIME + 10**12)
        self.assertEqual(scenes.rank(scene, self.copy), 0, "a copy of the bytes under the recorded name is the one that counts")

    def test_a_save_that_the_copy_no_longer_holds_stops_the_travel_with_a_message_that_says_so(self):
        scene = self.scene(paths=("manualsave2",))
        (self.copy / ACCOUNT / "manualsave2.dat").write_bytes(b"written again by the game")  # the hash is another
        with self.assertRaisesRegex(machine.Failed, r"manualsave2.dat is not in the session's copy of the saves"):
            scenes.rank(scene, self.copy)
        (self.copy / ACCOUNT / "manualsave2.dat").unlink()
        fake = Terminal(self.clock, copy=self.copy)
        with self.assertRaisesRegex(machine.Failed, "not in the session's copy of the saves"):
            self.travel(fake, scene)
        self.assertEqual(fake.presses, [], "nothing was pressed for a save that is not there")
        with self.assertRaisesRegex(machine.Failed, "session's copy of the saves cannot be read"):
            scenes.rank(scene, self.root / "nowhere")

    def test_the_same_bytes_in_two_saves_leave_the_place_uncertain_unless_one_has_the_recorded_name(self):
        scene = self.scene(paths=("manualsave2",))
        data = (self.copy / ACCOUNT / "manualsave2.dat").read_bytes()
        self.write(self.copy, f"{ACCOUNT}/manualsave9.dat", data, TIME + 10**12)
        self.assertEqual(scenes.rank(scene, self.copy), 2)  # the file with the recorded name is the save, not its newer twin
        os.replace(self.copy / ACCOUNT / "manualsave2.dat", self.copy / ACCOUNT / "manualsave8.dat")
        with self.assertRaisesRegex(machine.Failed, "2 manual saves in the session's copy have the content.*not certain"):
            scenes.rank(scene, self.copy)

    def test_a_save_that_is_not_manual_or_has_a_twin_in_time_has_no_certain_rank(self):
        with self.assertRaisesRegex(machine.Failed, "not a manual save"):
            scenes.rank(self.scene("auto", ("autosave0",)), self.copy)
        scene = self.scene("twin", ("manualsave1",))
        self.write(self.copy, f"{ACCOUNT}/manualsave3.dat", b"same time", TIME + 9 * 10_000_000_000)  # as manualsave1
        with self.assertRaisesRegex(machine.Failed, "not certain"):
            scenes.rank(scene, self.copy)
        with self.assertRaisesRegex(machine.Failed, "exactly one save"):
            scenes.rank(scenes.Scene("many", ("a", "b"), "note"), self.copy)

    def test_the_whole_way_from_free_movement_to_the_loaded_scene(self):
        fake = Terminal(self.clock, load=19.0)
        result = self.switch(fake)  # rank 1
        self.assertEqual(fake.loaded, (1, 1))
        self.assertEqual([b for _, b, state in fake.presses if state not in Game.ALLOWED],
                         ["start", "left", "up", "a", "down", "down", "a", "rb", "down", "a", "left", "a"])
        self.assertEqual((fake.forbidden, fake.bad, fake.stray, fake.lost), ([], [], [], []))
        self.assertEqual(result["rank"], 1)
        self.assertEqual(result["recaps"], 1)
        self.assertEqual(result["notice"], [NOTICE])
        self.assertEqual(fake.state, "world")
        self.assertTrue(any("loading save number 1" in line for line in self.said))

    def test_the_first_place_of_the_list_needs_no_down(self):
        fake = Terminal(self.clock)
        self.switch(fake, self.scene("newest", ("manualsave10",)))
        self.assertEqual(fake.loaded, (1, 0))

    def test_a_down_is_not_an_edge_until_the_last_down_was_released(self):
        class LatePoll(Terminal):
            def ask(self, *words):
                press = words[:2] == ("pad", "down") and self.state == "list"
                if press and self.mask == scenes.BUTTONS["down"] and self.clock.now < self.a_until:
                    return {"ok": True}  # the old sample is still DOWN. No new edge in the list
                result = super().ask(*words)
                if press:
                    self.a_until = self.clock.now + .74
                return result

        fake = LatePoll(self.clock)
        self.switch(fake, self.scene("oldest", ("manualsave0",)))
        self.assertEqual(fake.loaded, (1, 3))

    def test_a_stuck_down_aborts_the_walk_instead_of_confirming_a_different_row(self):
        class Stuck(Terminal):
            def ask(self, *words):
                result = super().ask(*words)
                if self.state == "list" and words[:2] == ("pad", "down"):
                    self.a_until = self.clock.now + 60
                return result

        fake = Stuck(self.clock)
        with self.assertRaisesRegex(machine.Failed, "release of DOWN"):
            self.switch(fake, self.scene("oldest", ("manualsave0",)))
        self.assertEqual([b for _, b, where in fake.presses if where == "list"], ["rb", "down"])
        self.assertIsNone(fake.loaded)

    def test_reviewed_slot_stops_when_a_read_down_did_not_move_the_selection(self):
        fake = Terminal(self.clock, copy=self.copy, lose_down=1)
        with self.assertRaisesRegex(machine.Failed, "slot was not verified"):
            self.switch(fake, review=self.review(fake))
        self.assertEqual([b for _, b, state in fake.presses if state == "list"], ["rb", "down"])
        self.assertIsNone(fake.loaded)

    def test_reviewed_slot_refuses_a_save_menu_and_accepts_a_visible_load(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=2)
        with self.assertRaisesRegex(machine.Failed, "system was not verified"):
            self.switch(fake, scene, review=self.review(fake))
        self.assertEqual([b for _, b, state in fake.presses if state == "system"], ["down", "down"])
        self.assertFalse(fake.made)
        verified = Terminal(self.clock, copy=self.copy)
        self.assertEqual(self.switch(verified, scene, review=self.review(verified))["rank"], 1)
        self.assertEqual(verified.loaded_file, "manualsave2.dat")

    def test_reviewed_slot_with_unverified_dialog_has_no_final_confirmation(self):
        fake = Terminal(self.clock, copy=self.copy)
        verified = self.review(fake)
        with self.assertRaisesRegex(machine.Failed, "confirm was not verified"):
            self.switch(fake, review=lambda step, row, stamp: step != "confirm" and verified(step, row, stamp))
        self.assertEqual([b for _, b, state in fake.presses if state == "list"], ["rb", "down", "a", "left"])
        self.assertIsNone(fake.loaded)

    def test_a_different_page_after_the_tab_is_not_scrolled_or_confirmed(self):
        class Closed(Terminal):
            def ask(self, *words):
                if self.state == "list" and self.tab == 1 and words == ("menu",):
                    return {"ok": True, "known": True, "ready": True, "pages": list(scenes.SYSTEM)}
                return super().ask(*words)

        fake = Closed(self.clock)
        with self.assertRaisesRegex(machine.Failed, "page changed"):
            self.switch(fake)
        self.assertEqual([b for _, b, where in fake.presses if where == "list"], ["rb"])
        self.assertIsNone(fake.loaded)

    def test_a_copy_that_changes_between_left_and_final_a_cannot_load_a_different_save(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy)
        press = fake.press

        def change_after_left(button):
            press(button)
            if fake.state == "list" and button == "left":
                self.stray_save()

        fake.press = change_after_left
        with self.assertRaisesRegex(machine.Failed, "manual save changed") as stopped:
            self.switch(fake, scene)
        self.assertNotIn(ACCOUNT, str(stopped.exception))
        self.assertEqual([b for _, b, state in fake.presses if state == "list"], ["rb", "down", "a", "left"])
        self.assertIsNone(fake.loaded)

    def test_a_wrong_world_is_never_followed_by_another_start(self):
        scene = self.scene(paths=("manualsave2",))
        self.travel(Terminal(self.clock), scene)  # establish the scene's place
        fake = Terminal(self.clock, copy=self.copy, lose_down=1)
        with self.assertRaisesRegex(machine.Failed, "from where scene interior"):
            self.travel(fake, scene)
        self.assertEqual([button for _, button, _ in fake.presses].count("start"), 1)
        self.assertEqual(fake.loaded_file, "manualsave10.dat")
        self.assertEqual((fake.forbidden, fake.made), ([], []))

    def test_the_list_can_appear_before_it_accepts_a_tab_change(self):
        class Opening(Terminal):
            def press(self, button):
                if self.state == "list" and button == "rb" and self.clock.now - self.since < .75:
                    self.presses.append((self.clock.now, button, self.state))
                    return  # the pad reports RB, but the list has not enabled its tabs
                super().press(button)

        fake = Opening(self.clock)
        self.switch(fake)
        self.assertEqual(fake.loaded, (1, 1))

    def test_the_first_row_waits_for_the_manual_tab_even_without_a_down(self):
        class Changing(Terminal):
            due = picked = None

            def advance(self):
                super().advance()
                if self.due is not None and self.clock.now >= self.due:
                    self.tab, self.cursor, self.due = 1, 0, None

            def press(self, button):
                if self.state == "list" and button == "rb":
                    self.presses.append((self.clock.now, button, self.state))
                    self.due = self.clock.now + .75
                    return
                if self.state == "list" and button == "a" and not self.question:
                    self.picked = self.tab, self.cursor
                super().press(button)
                if self.state == "loading" and self.picked is not None:
                    self.loaded = self.picked  # the confirmation retains the row it opened on

        fake = Changing(self.clock)
        self.switch(fake, self.scene("newest", ("manualsave10",)))
        self.assertEqual(fake.loaded, (1, 0))

    def test_manual_rows_have_time_to_scroll_after_a_read_down(self):
        class Scrolling(Terminal):
            settling = 0

            def press(self, button):
                if self.state == "list" and button == "down":
                    if self.clock.now < self.settling:
                        self.lose_down += 1
                    self.settling = self.clock.now + .48
                return super().press(button)

        fake = Scrolling(self.clock)
        self.switch(fake, self.scene("oldest", ("manualsave0",)))
        self.assertEqual(fake.loaded, (1, 3))

    def test_a_deep_place_is_reached_with_every_down_read_and_spaced(self):
        fake = Terminal(self.clock)
        self.switch(fake, self.scene("oldest", ("manualsave0",)))  # rank 3
        downs = [when for when, button, state in fake.presses if button == "down" and state == "list"]
        self.assertEqual(len(downs), 3)
        self.assertTrue(all(b - a >= scenes.LIST_STEP for a, b in zip(downs, downs[1:])))
        self.assertEqual(fake.loaded, (1, 3))

    def test_a_wheel_that_was_not_open_is_closed_with_b_and_tried_again(self):
        fake = Terminal(self.clock, lose_left=1)
        self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state in ("map", "cargo")],
                         ["left", "up", "a", "b", "left", "up", "a"])
        self.assertEqual((fake.loaded, fake.forbidden), ((1, 1), []))

    def test_a_wheel_that_fails_three_times_stops_before_the_list(self):
        fake = Terminal(self.clock, lose_left=9)
        with self.assertRaisesRegex(machine.Failed, r"did not lead to System in 3 tries.*\[2, 16, 28, 5\]"):
            self.switch(fake)
        self.assertIsNone(fake.loaded)
        self.assertEqual(fake.forbidden, [])

    def test_a_wheel_that_led_to_a_page_nobody_has_named_is_backed_out_of_with_b_and_tried_again(self):
        fake = Terminal(self.clock, lose_up=1)  # Up was not read: A opened the entry the wheel stood on, pages 25 and 27
        self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state in ("map", "entry")],
                         ["left", "up", "a", "b", "b", "left", "down", "down", "a"])
        self.assertEqual((fake.loaded, fake.forbidden, fake.bad, fake.stray), ((1, 1), [], [], []))
        self.assertTrue(any("A led to [2, 16, 28, 25, 27]" in line for line in self.said), self.said)

    def test_a_wheel_that_keeps_leading_to_an_unnamed_page_stops_after_three_tries_with_what_it_saw(self):
        fake = Terminal(self.clock, lose_up=99)
        with self.assertRaisesRegex(machine.Failed, r"did not lead to System in 3 tries.*\[2, 16, 28, 25, 27\]"):
            self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state == "map" and b == "a"], ["a"] * 3)
        self.assertEqual((fake.loaded, fake.forbidden, fake.state), (None, [], "map"))

    def test_a_wheel_that_remembers_another_entry_is_taken_to_system_from_there(self):
        scene = self.scene(paths=("manualsave2",))
        for marked, page in enumerate(wheel.ENTRIES):  # UP goes one entry on from each, as 26, 25, 52, 32 did in owner.log
            with self.subTest(page=page):
                fake = Terminal(self.clock, marked=marked)
                self.switch(fake, scene)
                self.assertEqual((fake.loaded, fake.forbidden, fake.bad), ((1, 1), [], []))
                self.assertEqual([b for _, b, _ in fake.presses].count("start"), 1)
        fake = Terminal(self.clock, marked=0)  # an earlier walk reached System and lost a press after it
        self.switch(fake, scene)
        self.assertEqual([b for _, b, state in fake.presses if state in ("map", "entry")],
                         ["left", "up", "a", "b", "left", "down", "a"])

    def test_a_wheel_that_does_not_follow_down_is_walked_the_other_way_round(self):
        fake = Terminal(self.clock, marked=0, deaf=("down",))
        self.switch(fake)
        self.assertEqual(fake.loaded, (1, 1))
        self.assertEqual([b for _, b, state in fake.presses if state == "map"][-10:], ["left", *["up"] * 8, "a"])

    def test_a_wheel_that_did_not_open_in_between_still_stands_where_it_was(self):
        fake = Terminal(self.clock, marked=0)
        press, lefts = fake.press, []

        def second_left_lost(button):
            if button == "left" and fake.state == "map":
                lefts.append(button)
                fake.lose_left = int(len(lefts) == 2)
            press(button)

        fake.press = second_left_lost
        self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state in ("map", "entry", "cargo")],
                         ["left", "up", "a", "b", "left", "down", "a", "b", "left", "down", "a"])

    def test_no_more_than_three_b_are_pressed_to_back_out_of_a_page(self):
        fake = Terminal(self.clock, lose_up=1, entry=(25, 27, 31, 33))
        with self.assertRaisesRegex(machine.Failed, r"after 3 B the game still shows \[2, 16, 28, 25\]; nothing more"):
            self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state == "entry"], ["b"] * 3)

    def test_a_b_that_is_read_and_changes_nothing_is_not_pressed_again(self):
        fake = Terminal(self.clock, lose_up=1, stuck_entry=True)
        with self.assertRaisesRegex(machine.Failed, r"after B: expected \[\[2, 16, 28\]\], the game shows \[2, 16, 28, 25, 27\]; nothing more"):
            self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state == "entry"], ["b"])

    def test_a_page_that_was_not_expected_stops_it_with_what_was_seen(self):
        fake = Terminal(self.clock, start_leads_to="odd")
        with self.assertRaisesRegex(machine.Failed, r"after Start: expected \[\[2, 16, 28\]\], the game shows \[55\].*nothing more"):
            self.switch(fake)
        self.assertEqual([b for _, b, _ in fake.presses], ["start"])

    def test_a_standalone_system_screen_cannot_be_used_to_load_a_scene(self):
        fake = Terminal(self.clock, start_leads_to="odd")
        fake.PAGES = {**fake.PAGES, "odd": (19,)}
        with self.assertRaisesRegex(machine.Failed, r"after Start.*\[19\].*map"):
            self.travel(fake, self.scene(paths=("manualsave2",)))
        # This page ignores B, so the one B on it ends the walk.
        self.assertEqual([key for _, key, _ in fake.presses], ["start", "b"])
        self.assertIsNone(fake.loaded)

    def test_travelling_backs_out_of_a_page_it_did_not_expect_and_tries_again_slower(self):
        fake = Terminal(self.clock, lose_left=3)  # the wheel does not open three times, which ends the first try
        result = scenes.travel(self.scene(paths=("manualsave2",)), self.copy, fake.ask, self.said.append, self.clock.now + 300)
        self.assertEqual((fake.loaded, fake.forbidden, fake.stray, result["rank"]), ((1, 1), [], [], 1))
        starts = [when for when, button, state in fake.presses if button == "start"]
        self.assertEqual(len(starts), 2)
        lefts = [when for when, button, state in fake.presses if button == "left" and state == "map"]
        self.assertGreater(lefts[-1] - starts[-1], 1.2 * (lefts[0] - starts[0]))
        self.assertTrue(any("going back to the world" in line for line in self.said))

    def travel(self, fake, scene, limit=900):
        return scenes.travel(scene, self.copy, fake.ask, self.said.append, self.clock.now + limit)

    def stray_save(self, name="manualsave11"):
        """What a Save the bench did not mean leaves in the copy: a manual save newer than all the others."""
        self.write(self.copy, f"{ACCOUNT}/{name}.dat", b"made by the game", TIME + 10**12)

    def test_a_save_that_appears_at_the_top_of_the_copy_between_two_travels_does_not_shift_the_second(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy)
        self.assertEqual((self.travel(fake, scene)["rank"], fake.loaded_file), (1, "manualsave2.dat"))
        self.stray_save()  # the list now has one more entry above every other: the backup knows nothing of it
        result = self.travel(fake, scene)
        self.assertEqual((result["rank"], fake.loaded_file), (2, "manualsave2.dat"))
        self.assertEqual((fake.made, fake.forbidden, fake.bad), ([], [], []))

    def test_a_down_that_the_game_did_not_read_stops_the_walk_before_the_a_on_system(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, unread_down=2)  # without Down the cursor stays on Save, the first entry
        with self.assertRaisesRegex(machine.Failed, "did not read the press of DOWN"):
            self.switch(fake, scene)
        self.assertEqual(([b for _, b, state in fake.presses if state == "system"], fake.mode, fake.made), ([], "load", []))

    def test_loading_the_most_recent_instead_of_opening_the_list_stops_the_travel(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=1)
        with self.assertRaisesRegex(scenes.UnsafeReload, "loading began before the list"):
            self.travel(fake, scene)
        self.assertEqual((fake.loaded_file, fake.made), ("manualsave10.dat", []))
        self.assertEqual([button for _, button, _ in fake.presses].count("start"), 1)

    def test_a_list_that_saves_is_left_after_its_first_save_and_no_second_a_is_pressed(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=2, saving="row")  # both Downs read, A lands on Save
        with self.assertRaisesRegex(scenes.UnsafeReload, "a manual save changed") as stopped:
            self.switch(fake, scene)
        self.assertNotIn(ACCOUNT, str(stopped.exception))
        self.assertEqual((fake.made, fake.forbidden, fake.loaded), (["manualsave11.dat"], [], None))

    def test_a_page_over_the_list_that_the_load_list_never_shows_is_left_with_b_and_no_a_is_pressed_on_it(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=2, saving="page")
        with self.assertRaisesRegex(machine.Failed, r"\[2, 16, 28, 19, 18, 31\], a page the load list never shows; backed out with B"):
            self.switch(fake, scene)
        buttons = [b for _, b, state in fake.presses if state not in Game.ALLOWED]
        self.assertEqual((fake.made, fake.state, buttons[-3:], buttons.count("a")), ([], "map", ["b", "b", "b"], 3))  # wheel, System, row

    def test_after_a_save_the_game_made_by_mistake_the_travel_stops(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=2, saving="row")
        with self.assertRaisesRegex(scenes.UnsafeReload, "before the question's Left: a manual save changed"):
            self.travel(fake, scene)
        self.assertEqual((fake.loaded_file, fake.made, fake.forbidden), (None, ["manualsave11.dat"], []))
        self.assertEqual([button for _, button, _ in fake.presses].count("start"), 1)

    def test_a_save_that_shares_pages_with_load_is_reported_even_after_the_final_a(self):
        scene = self.scene(paths=("manualsave2",))
        fake = Terminal(self.clock, copy=self.copy, lose_system_down=2)  # the Save list has the pages and the question of Load
        with self.assertRaisesRegex(scenes.UnsafeReload, "after the question: a manual save changed"):
            self.travel(fake, scene)  # its A writes and the load screen never comes
        self.assertEqual((fake.loaded_file, fake.made, fake.forbidden), (None, ["manualsave11.dat"], []))
        self.assertEqual([button for _, button, _ in fake.presses].count("start"), 1)

    def test_the_first_entry_of_a_scene_is_where_the_game_stands_and_is_kept_in_its_folder(self):
        scene = self.scene(paths=("manualsave2",))
        result = self.travel(Terminal(self.clock), scene)  # rank 1: the second place of the list
        self.assertEqual(result["place"], [1000.0, 100.0, 0.0])
        written = json.loads((self.lab / "scenes" / "interior" / "place.json").read_text())
        self.assertEqual(written["position"], [1000.0, 100.0, 0.0])
        self.assertTrue(any("place of scene interior" in line and "first" in line for line in self.said), self.said)

    def test_a_wrong_place_ends_the_travel_with_what_was_seen(self):
        scene = self.scene(paths=("manualsave2",))
        self.travel(Terminal(self.clock), scene)
        with self.assertRaisesRegex(machine.Failed, r"stands at \[0, 100, 0\], 1000 m from where scene interior stands \(\[1000, 100, 0\]\)"):
            self.travel(Terminal(self.clock, lose_down=99), scene)

    def test_a_place_within_reach_of_the_remembered_one_is_the_place(self):
        scene = self.scene(paths=("manualsave2",))
        (self.lab / "scenes" / "interior" / "place.json").write_text(json.dumps({"position": [1000 + scenes.FAR - 1, 100, 0]}))
        self.assertEqual(self.travel(Terminal(self.clock), scene)["place"], [1000.0, 100.0, 0.0])
        (self.lab / "scenes" / "interior" / "place.json").write_text(json.dumps({"position": [1000 + scenes.FAR + 1, 100, 0]}))
        with self.assertRaisesRegex(machine.Failed, "from where scene interior"):
            self.travel(Terminal(self.clock), scene)

    def test_what_the_view_held_before_the_load_is_not_believed(self):
        scene = self.scene(paths=("manualsave2",))
        self.travel(Terminal(self.clock), scene)
        fake = Terminal(self.clock, stale=3)  # three answers with no new frame drawn: they say where it stood before
        fake.seen_before = (0.0, 0.0, 0.0)
        self.assertEqual(self.travel(fake, scene)["place"], [1000.0, 100.0, 0.0])
        self.assertEqual(len([1 for _, b, _ in fake.presses if b == "start"]), 1, "it waited for a frame, and did not try again")

    def test_a_game_that_does_not_say_where_it_stands_fails_the_travel_and_a_place_that_cannot_be_read_stops_it(self):
        scene = self.scene(paths=("manualsave2",))
        with self.assertRaisesRegex(machine.Failed, "does not say where its camera stands"):
            self.travel(Terminal(self.clock, shows=False), scene)
        self.assertFalse((self.lab / "scenes" / "interior" / "place.json").exists())
        (self.lab / "scenes" / "interior" / "place.json").write_text("{")
        with self.assertRaisesRegex(machine.Failed, "place.json cannot be read"):
            self.travel(Terminal(self.clock), scene)

    def test_a_scene_that_is_not_recorded_has_no_place_to_check(self):
        fake = Terminal(self.clock, shows=False)
        found = survey.candidates(self.lab)[0]
        self.assertIsNone(found.home)
        self.assertIsNone(scenes.check_place(found, fake.ask, self.said.append, self.clock.now + 60))

    def test_travelling_starts_under_a_menu_that_a_trial_left_open_and_with_vr_still_on(self):
        fake = Terminal(self.clock)
        fake.move("cargo")
        fake.vr_on = True
        scenes.travel(self.scene(paths=("manualsave2",)), self.copy, fake.ask, self.said.append, self.clock.now + 300)
        self.assertEqual((fake.loaded, fake.vr_on, fake.forbidden, fake.bad), ((1, 1), False, [], []))

    def test_travelling_gives_up_after_the_slowest_try_and_says_what_it_saw(self):
        fake = Terminal(self.clock, lose_left=99)
        with self.assertRaisesRegex(machine.Failed, r"did not lead to System in 3 tries.*\[2, 16, 28, 5\]"):
            scenes.travel(self.scene(paths=("manualsave2",)), self.copy, fake.ask, self.said.append, self.clock.now + 300)
        self.assertEqual((len([1 for _, b, _ in fake.presses if b == "start"]), fake.loaded), (len(scenes.PACES), None))

    def test_a_page_of_the_list_without_the_map_under_it_is_left_with_b(self):
        self.assertEqual(scenes.answer((19,), True, leaving=True), "b")
        self.assertIsNone(scenes.answer((2, 16, 28, 19), True))

    def test_vr_or_first_person_on_stops_it_before_any_press(self):
        fake = Terminal(self.clock)
        fake.vr_on = True
        with self.assertRaisesRegex(machine.Failed, "owns the controller"):
            self.switch(fake)
        self.assertEqual((fake.presses, fake.lost), ([], []))

    def test_it_starts_only_from_free_movement(self):
        fake = Terminal(self.clock)
        fake.move("notice")
        with self.assertRaisesRegex(machine.Failed, r"free movement.*\[77\].*run enter first"):
            self.switch(fake)
        self.assertEqual(fake.presses, [])

    def test_a_button_on_the_never_list_is_refused_before_it_is_pressed(self):
        fake = Terminal(self.clock)
        with mock.patch.object(scenes, "NEVER", ("start", "down")):  # the list holds X and Y: Y deletes a save
            with self.assertRaisesRegex(machine.Failed, "never pressed here"):
                self.switch(fake)
        self.assertEqual(fake.presses, [])
        self.assertEqual(scenes.NEVER, ("x", "y"))

    def test_the_deadline_stops_it_midway(self):
        fake = Terminal(self.clock)
        with self.assertRaisesRegex(machine.Failed, "deadline"):
            self.switch(fake, limit=3)
        self.assertIsNone(fake.loaded)

    def test_a_game_that_dies_midway_is_reported(self):
        fake = Terminal(self.clock, dies_at=4.0)
        with self.assertRaisesRegex(machine.Failed, "stopped answering while switching"):
            self.switch(fake)

    def test_a_way_that_ended_on_that_page_says_what_was_pressed_going_back_and_presses_no_a(self):
        fake = Terminal(self.clock, lose_up=1, stuck_entry=True)  # Up was not read: A on the wheel opened 25 and 27
        with self.assertRaisesRegex(machine.Failed, r"page 27 ignored 5 presses \(5 in all, B B B B B\)"):
            self.travel(fake, self.scene(paths=("manualsave2",)))
        self.assertEqual([b for _, b, state in fake.presses if state == "entry"], ["b"] * (1 + scenes.TRIES))
        self.assertTrue(any("going back to the world" in line for line in self.said), self.said)

    def test_a_notice_that_comes_some_seconds_after_the_world_looked_free_is_answered_before_the_walk_ends(self):
        fake = Terminal(self.clock, notice_late=8.0)  # as on 2026-12-18: the world was free at 3 s, and not at 9
        result = self.switch(fake)
        self.assertEqual((result["notice"], fake.state), ([NOTICE], "world"))
        self.assertGreaterEqual(self.clock.now - fake.since, scenes.QUIET)

    def test_a_world_that_stays_quiet_after_a_load_is_trusted_when_the_watch_ends(self):
        fake = Terminal(self.clock, notice_late=9999.0)
        self.switch(fake)
        self.assertGreaterEqual(self.clock.now - fake.since, scenes.AFTER_LOAD)
        self.assertLess(self.clock.now - fake.since, scenes.AFTER_LOAD + 2)

    def test_a_camera_that_is_put_at_the_saved_place_some_seconds_after_the_world_is_free_is_waited_for(self):
        scene = self.scene(paths=("manualsave2",))
        self.travel(Terminal(self.clock), scene)  # learns the place: 1000, 100, 0
        fake = Terminal(self.clock, early=(5000.0, 5000.0, 0.0), early_for=16.0)  # the load puts the player elsewhere first
        result = self.travel(fake, scene)
        self.assertEqual((result["place"], len([1 for _, b, _ in fake.presses if b == "start"])), ([1000.0, 100.0, 0.0], 1))
        self.assertTrue(any("camera reached the place of the scene" in line for line in self.said), self.said)

    def test_the_place_learned_on_a_first_entry_is_where_the_camera_stays_and_not_where_it_passes(self):
        fake = Terminal(self.clock, early=(5000.0, 5000.0, 0.0), early_for=16.0)
        result = self.travel(fake, self.scene(paths=("manualsave2",)))
        written = json.loads((self.lab / "scenes" / "interior" / "place.json").read_text())
        self.assertEqual((result["place"], written["position"]), ([1000.0, 100.0, 0.0], [1000.0, 100.0, 0.0]))

    def test_a_camera_that_never_reaches_the_place_fails_after_the_wait_and_says_where_it_stood(self):
        scene = self.scene(paths=("manualsave2",))
        self.travel(Terminal(self.clock), scene)
        fake = Terminal(self.clock, early=(5000.0, 5000.0, 0.0), early_for=9999.0)
        fake.move("world")
        fake.loaded = (1, 1)  # a world that has been entered, with the player elsewhere
        began = self.clock.now
        with self.assertRaisesRegex(machine.Failed, r"stands at \[5000, 5000, 0\], \d+ m from where scene interior stands"):
            scenes.check_place(scene, fake.ask, self.said.append, self.clock.now + 300)
        self.assertGreaterEqual(self.clock.now - began, scenes.PLACE_WAIT)
        self.assertLess(self.clock.now - began, scenes.PLACE_WAIT + 2 * scenes.SHOWS)

    def test_a_camera_that_keeps_moving_is_not_taken_for_a_place_until_the_wait_is_over(self):
        track = lambda ask, deadline: (self.clock.now * 10.0, 0.0, 0.0)  # ten metres every second
        began = self.clock.now
        with mock.patch.object(scenes, "stands", track):
            scenes.arrived(None, self.said.append, self.clock.now + 300, track(None, 0), None)
        self.assertGreaterEqual(self.clock.now - began, scenes.PLACE_WAIT)

    def test_a_recap_that_needs_a_second_b_gets_it(self):
        fake = Terminal(self.clock)
        fake.ignore_recap = 1
        result = self.switch(fake)
        self.assertEqual([b for _, b, state in fake.presses if state == "recap"], ["b", "b"])
        self.assertEqual((result["recaps"], fake.stray), (1, []))


if __name__ == "__main__":
    unittest.main()
