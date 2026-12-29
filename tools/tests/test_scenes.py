import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game
import machine
import saves
import scenes
import survey

CLOSED = lambda: []
TIME = 1_700_000_000_000_000_000
ACCOUNT = "76561198000000000"
SAVES = ["autosave0", "autosave1", "checkpointsave0", "manualsave0", "manualsave1", "manualsave2", "manualsave10"]
KEPT = ["profile.dat", "game_settings.cfg", "bindings.cfg", "scdat/shot.dat", "steam_autocloud.vdf"]


class Lab(unittest.TestCase):
    """A synthetic save folder and its backup in a lab. Manual saves get newer in the order manualsave0, 1, 2, 10."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="ds2vr-scenes-test-")
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.lab, self.source = self.root / "lab", self.root / "personal" / "Documents" / "Example"
        self.store = self.lab / "saves"
        names = [f"{ACCOUNT}/{rel}" for rel in KEPT] + [f"{ACCOUNT}/{name}.dat" for name in SAVES] + ["Example.log"]
        for number, rel in enumerate(names):
            self.write(self.source, rel, f"content of {rel}".encode(), TIME + number * 10_000_000_000)
        self.backup = saves.backup(self.source, self.store, CLOSED)[0]

    def write(self, root, rel, data, time=TIME):
        path = Path(root) / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        os.utime(path, ns=(time, time))

    def scene(self, name="interior", paths=("manualsave1",), **more):
        return scenes.add(self.lab, name, self.backup, [f"{ACCOUNT}/{p}.dat" for p in paths], "a technical note", **more)


class Records(Lab):
    def test_a_scene_is_a_file_of_the_lab_that_points_into_the_store(self):
        scene = self.scene(entered="continue, two presses")
        self.assertEqual(scenes.names(self.lab), ["interior"])
        row = json.loads((self.lab / "scenes" / "interior" / "scene.json").read_text())
        manifest = saves.load(self.store, self.backup)
        held = {e["path"]: e for e in manifest["files"]}[f"{ACCOUNT}/manualsave1.dat"]
        self.assertEqual(row["saves"], [{key: held[key] for key in ("path", "sha256", "size", "mtime_ns")}])
        self.assertEqual((row["backup"], row["entered"]), (self.backup, "continue, two presses"))
        loaded = scenes.load(self.lab, "interior")
        self.assertEqual((loaded.name, loaded.saves, loaded.note, loaded.entered), (scene.name, scene.saves, "a technical note",
                                                                                   "continue, two presses"))
        self.assertEqual(loaded.saves, (f"{ACCOUNT}/manualsave1.dat",))

    def test_an_unknown_or_unsafe_name_is_refused(self):
        self.scene()
        for name in ("cargo", "../interior", "Interior", ""):
            with self.assertRaisesRegex(machine.Failed, "no scene named"):
                scenes.load(self.lab, name)
        for name in ("../escape", "Upper", "x" * 40):
            with self.assertRaises(machine.Failed):
                scenes.add(self.lab, name, self.backup, [f"{ACCOUNT}/manualsave1.dat"], "note")
        self.assertFalse((self.root / "escape").exists())
        with self.assertRaisesRegex(machine.Failed, "free scene name"):
            self.scene()

    def test_only_saves_of_the_backup_can_be_a_scene(self):
        for paths in ([f"{ACCOUNT}/manualsave99.dat"], [f"{ACCOUNT}/profile.dat"], []):
            with self.assertRaises(machine.Failed):
                scenes.add(self.lab, "odd", self.backup, paths, "note")
        self.assertEqual(scenes.names(self.lab), [])

    def test_the_backup_of_a_scene_survives_prune(self):
        scene = self.scene()
        for number in range(4):  # newer backups that no longer hold the file at all
            (self.source / ACCOUNT / "manualsave1.dat").unlink(missing_ok=True)
            self.write(self.source, f"{ACCOUNT}/later.dat", bytes([number]) * 100, TIME + 10**12 + number)
            saves.backup(self.source, self.store, CLOSED)
        saves.prune(self.store, keep=1)
        self.assertIn(self.backup, saves.names(self.store))
        self.assertEqual(saves.problems(self.store, {"files": [entry._asdict() for entry in scene.files]}), [])
        self.assertEqual(scenes.load(self.lab, "interior").files, scene.files)

    def test_loading_puts_back_a_keep_mark_that_was_removed(self):
        self.scene()
        saves.flag(self.store, self.backup).unlink()
        scenes.load(self.lab, "interior")
        self.assertTrue(saves.flag(self.store, self.backup).exists())

    def test_a_scene_whose_backup_is_gone_does_not_load(self):
        self.scene()
        (self.store / "manifests" / f"{self.backup}.json").unlink()
        with self.assertRaisesRegex(machine.Failed, "cannot be read"):
            scenes.load(self.lab, "interior")


class Survey(Lab):
    def test_candidates_are_the_manual_saves_in_number_order(self):
        found = survey.candidates(self.lab)
        self.assertEqual([s.name for s in found], ["manualsave0", "manualsave1", "manualsave2", "manualsave10"])
        self.assertEqual(found[3].saves, (f"{ACCOUNT}/manualsave10.dat",))
        self.assertTrue(all(s.store == self.store and s.files for s in found))

    def survey(self, go, recover=lambda: None, look=lambda scene: {"picture": f"pictures/{scene.name}.png"}):
        return survey.survey(self.lab, go, look, recover)

    def test_the_saves_are_visited_newest_first_in_one_game_and_recorded_with_how_and_a_picture(self):
        visited = []

        def go(scene):
            visited.append(scene.name)
            if scene.name == "manualsave2":
                raise machine.Failed("the load list did not open")
            return {"ok": True, "rank": len(visited) - 1}

        recovered = []
        rows = self.survey(go, recover=lambda: recovered.append(visited[-1]))
        self.assertEqual(visited, ["manualsave10", "manualsave2", "manualsave1", "manualsave0"])
        self.assertEqual(rows[0]["entered"], {"ok": True, "rank": 0})
        self.assertEqual(rows[0]["picture"], "pictures/manualsave10.png")
        self.assertEqual(rows[1]["failed"], "the load list did not open")
        self.assertNotIn("picture", rows[1])
        self.assertEqual(recovered, ["manualsave2"])  # only after the one that failed
        self.assertEqual(json.loads((self.lab / "scenes" / "survey.json").read_text())["rows"], rows)
        self.assertEqual(scenes.names(self.lab), [])  # a survey records no scene
        visited.clear()
        self.survey(go)
        self.assertEqual(visited, [])  # once

    def test_a_game_that_cannot_be_brought_back_stops_the_survey_with_both_reasons_and_keeps_the_rows(self):
        def go(scene):
            if scene.name == "manualsave2":
                raise machine.Failed("page 5 came up")
            return {"ok": True}

        def stuck():
            raise machine.Failed("page 77 is not one that may be pressed")

        with self.assertRaisesRegex(machine.Failed, "stopped at manualsave2: page 5 came up.*page 77"):
            self.survey(go, recover=stuck)
        rows = json.loads((self.lab / "scenes" / "survey.json").read_text())["rows"]
        self.assertEqual([r["scene"] for r in rows], ["manualsave10", "manualsave2"])
        self.assertIn("failed", rows[1])

    def test_a_picture_that_cannot_be_taken_is_a_failure_of_that_save_and_the_game_is_recovered(self):
        def look(scene):
            raise machine.Failed("no picture came")

        recovered = []
        rows = self.survey(lambda scene: {"ok": True}, recover=lambda: recovered.append(1), look=look)
        self.assertEqual(len(recovered), 4)
        self.assertTrue(all(row["failed"] == "no picture came" for row in rows))

    def test_an_unexpected_error_stops_the_survey_and_keeps_what_was_done(self):
        def go(scene):
            if scene.name == "manualsave1":
                raise ValueError("a bug, not a refusal")
            return {"ok": True}

        with self.assertRaises(ValueError):
            self.survey(go)
        rows = json.loads((self.lab / "scenes" / "survey.json").read_text())["rows"]
        self.assertEqual([r["scene"] for r in rows], ["manualsave10", "manualsave2"])


# --- enter and switch, against a scripted game -----------------------------------------------------------------------------

class Clock:
    """Time that only moves when the code under test sleeps, so a minute of play takes no time."""

    def __init__(self):
        self.now = 1000.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


NOTICE, ODD = 77, 55
SEES = 2.5  # the game looks for a missing controller only this often: a press before it does is lost


class Game:
    """What the mod answers, scripted: a slow start, the title that ignores a press, the loading screen, the world, and the
    offline notice that comes by itself and sometimes ignores the first OK. It remembers every press and where it fell."""

    ALLOWED = {"title": "a", "notice": "a", "recap": "b"}

    def __init__(self, clock, title_at=24.0, ignore_title=0, load=3.0, notices=1, notice_after=2.0, ignore_notice=0,
                 reads=True, accepts_hold=True, dies_at=None, after_title="loading", pause_after=None, queue=None,
                 shows=True, stale=0):
        self.clock, self.t0 = clock, clock.now
        self.title_at, self.ignore_title, self.load = title_at, ignore_title, load
        self.ignore_notice, self.reads, self.accepts_hold, self.dies_at = ignore_notice, reads, accepts_hold, dies_at
        self.after_title, self.pause_after, self.ignore_recap = after_title, pause_after, 0
        self.queue = list(queue) if queue is not None else [(notice_after, "notice")] * notices
        self.state, self.since = "boot", clock.now
        self.held_until = self.held_since = self.a_until = self.mask = 0
        self.presses, self.commands, self.stray, self.lost = [], [], [], []
        self.vr_on = False
        self.shows, self.stale, self.drawn, self.seen_before = shows, stale, 0, self.where()  # view: see `where`

    def move(self, state):
        self.state, self.since = state, self.clock.now

    @property
    def connected(self):
        return self.clock.now < self.held_until and self.clock.now - self.held_since >= SEES

    def advance(self):
        age, seconds = self.clock.now - self.since, self.clock.now - self.t0
        if self.state == "boot" and seconds >= 5:
            self.move("splash")
        elif self.state == "splash" and seconds >= self.title_at:
            self.move("title")
        elif self.state == "closing" and age >= 0.3:
            self.move(self.after_title)
        elif self.state == "loading" and age >= self.load:
            self.move("world")
        elif self.state == "world":
            if self.pause_after is not None and age >= self.pause_after:
                self.move("pause")
            elif self.queue and age >= self.queue[0][0]:
                self.move(self.queue.pop(0)[1])

    def pages(self):
        return {"splash": (38,), "title": (37,), "closing": (37,), "loading": (12,), "world": (), "recap": (26,),
                "notice": (NOTICE,), "pause": (2, 16, 28), "odd": (ODD,)}.get(self.state)

    def where(self):
        """Where the game's camera stands in the world, metres."""
        return (5000.0, 5000.0, 0.0)

    def view(self, words):
        """`view start` arms the probe, `view` says what it saw last. `stale`: that many answers come with no frame drawn
        since, still holding where the camera stood before."""
        if not self.shows:
            return {"ok": False, "why": "SourceSetConsumer is unavailable in this build"}
        if words == ("view",):
            if self.stale:
                self.stale -= 1
            else:
                self.drawn += 1
                self.seen_before = self.where()
        return {"ok": True, "armed": True, "calls": self.drawn, "last": {"record": {"position": list(self.seen_before)}}}

    def menu(self):
        pages = self.pages()
        if pages is None:
            return {"ok": True, "known": False, "why": "not yet"}
        return {"ok": True, "known": True, "mode": 0 if not pages else 1, "depth": len(pages), "pages": list(pages),
                "top": pages[-1] if pages else -1, "ready": self.state != "closing"}

    def press(self, button):
        now = self.clock.now
        self.presses.append((now, button, self.state))
        if self.ALLOWED.get(self.state) != button:
            self.stray.append((now, button, self.state))
        if self.state == "title":
            if self.ignore_title:
                self.ignore_title -= 1
            else:
                self.move("closing")
        elif self.state == "notice":
            if self.ignore_notice:
                self.ignore_notice -= 1
            else:
                self.move("world")
        elif self.state == "recap" and button == "b":
            if self.ignore_recap:
                self.ignore_recap -= 1
            else:
                self.move("world")

    def ask(self, *words):
        if self.dies_at is not None and self.clock.now >= self.t0 + self.dies_at:
            raise game.NoGame("the pipe is closed")
        self.advance()
        self.commands.append((self.clock.now, words))
        if words == ("menu",):
            return self.menu()
        if words == ("viewpoint", "status"):
            return {"ok": True, "menu_clear": self.state == "world", "flag": False}
        if words[:1] == ("view",):
            return self.view(words)
        if words == ("vr", "status"):
            return {"ok": True, "on": self.vr_on, "first_person": False}
        if words == ("vr", "off"):
            self.vr_on = False
            return {"ok": True}
        if words[:2] == ("pad", "hold"):
            if not self.accepts_hold:
                return {"ok": False, "why": "the virtual controller belongs to the VR session"}
            if self.clock.now >= self.held_until:
                self.held_since = self.clock.now
            self.held_until = self.clock.now + int(words[2]) / 1000
            return {"ok": True}
        if words == ("pad", "status"):
            shown = self.reads and self.clock.now < self.a_until
            return {"ok": True, "connected": self.connected, "buttons": self.mask if shown else 0}
        if words[0] == "pad" and len(words) == 3:
            if self.clock.now >= self.held_until:
                return {"ok": False, "why": "no controller"}
            if self.connected:
                self.a_until, self.mask = self.clock.now + 0.25, scenes.BUTTONS[words[1]]
                self.press(words[1])
            else:
                self.lost.append((self.clock.now, words[1]))
            return {"ok": True}
        return {"ok": False, "why": "no such command"}


class Entering(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        patch = mock.patch.object(scenes, "time", self.clock)
        patch.start()
        self.addCleanup(patch.stop)
        self.said = []

    def enter(self, fake, limit=120):
        return scenes.enter(fake.ask, self.said.append, self.clock.now + limit)

    def run_game(self, **settings):
        fake = Game(self.clock, **settings)
        return fake, self.enter(fake)

    def pressed(self, fake, button="a"):
        return [(when, state) for when, name, state in fake.presses if name == button]

    def test_a_slow_title_and_an_ignored_first_press_then_the_notice_and_nothing_after(self):
        fake, result = self.run_game(ignore_title=1)
        self.assertTrue(result["ok"])
        self.assertEqual(fake.stray, [])
        self.assertEqual(fake.lost, [])
        self.assertEqual([state for _, state in self.pressed(fake)], ["title", "title", "notice"])
        self.assertEqual(result["notice"], [NOTICE])
        self.assertEqual(fake.state, "world")
        self.assertLess(self.pressed(fake)[0][0] - fake.t0, 26)  # one look after the title came up at 24 s, no waiting past it
        self.assertGreaterEqual(self.pressed(fake)[0][0] - fake.t0, 24.4)
        self.assertLess(result["seconds"], 50)

    def test_no_press_is_made_before_the_game_has_picked_up_the_controller(self):
        fake, _ = self.run_game(title_at=6.0)  # the title is up before a controller held now would be noticed
        self.assertEqual(fake.lost, [])
        self.assertGreaterEqual(self.pressed(fake)[0][0] - fake.held_since, SEES)

    def test_a_press_is_never_sent_before_the_one_before_was_read_and_settled(self):
        fake, _ = self.run_game(ignore_title=2, ignore_notice=2)
        times = [when for when, _ in self.pressed(fake)]
        self.assertEqual(len(times), 3 + 3)
        self.assertTrue(all(b - a >= scenes.SETTLE for a, b in zip(times, times[1:])))

    def test_the_notice_that_ignores_the_first_ok_gets_a_second(self):
        fake, result = self.run_game(ignore_notice=1)
        self.assertEqual([state for _, state in self.pressed(fake)], ["title", "notice", "notice"])
        self.assertEqual(fake.stray, [])

    def test_a_notice_twice_is_dismissed_twice(self):
        fake, result = self.run_game(notices=2, notice_after=2.0)
        self.assertEqual([state for _, state in self.pressed(fake)], ["title", "notice", "notice"])
        self.assertEqual(fake.state, "world")
        self.assertEqual(fake.stray, [])

    def test_free_movement_is_not_final_until_the_notice_has_come_and_gone(self):
        fake, result = self.run_game(notice_after=2.8)  # just before a quiet world would be trusted
        self.assertEqual(fake.queue, [])
        self.assertEqual(self.pressed(fake)[-1][1], "notice")
        self.assertGreaterEqual(self.clock.now - fake.since, scenes.QUIET)
        self.assertLess(self.clock.now - fake.since, scenes.QUIET + 1)  # no fixed wait once the notice is gone

    def test_when_no_notice_comes_the_wait_for_it_ends(self):
        fake, result = self.run_game(notices=0)
        self.assertEqual(result["notice"], [])
        self.assertEqual([state for _, state in self.pressed(fake)], ["title"])
        self.assertGreaterEqual(self.clock.now - fake.since, scenes.NOTICE_WAIT)
        self.assertLess(self.clock.now - fake.since, scenes.NOTICE_WAIT + 2)
        self.assertEqual(fake.stray, [])

    def test_nothing_is_pressed_once_the_world_is_free(self):
        fake, _ = self.run_game(notices=0)
        self.assertTrue(all(when < fake.since for when, _, _ in fake.presses))
        later = [words for when, words in fake.commands if when > fake.since and words[0] == "pad"
                 and words[1] not in ("hold", "status")]
        self.assertEqual(later, [])
        self.assertGreater(len([1 for when, _ in fake.commands if when > fake.since]), 10)  # it kept looking, and only looked

    def test_the_story_recap_is_closed_with_b_and_its_second_b_too(self):
        fake, result = self.run_game(queue=[(1.0, "recap"), (3.0, "notice")])
        self.assertEqual([(button, state) for _, button, state in fake.presses], [("a", "title"), ("b", "recap"), ("a", "notice")])
        self.assertEqual((result["recaps"], result["notice"], fake.stray), (1, [NOTICE], []))
        again = Game(self.clock, queue=[(1.0, "recap")])
        again.ignore_recap = 1
        self.enter(again)
        self.assertEqual([button for _, button, state in again.presses if state == "recap"], ["b", "b"])
        self.assertEqual(again.stray, [])

    def test_a_long_loading_screen_is_waited_out(self):
        fake, _ = self.run_game(load=19.0)  # longer than a page nobody may press can stand
        self.assertEqual(fake.stray, [])
        self.assertEqual([state for _, state in self.pressed(fake)], ["title", "notice"])

    def test_an_unknown_page_is_never_pressed(self):
        fake = Game(self.clock, after_title="odd")
        with self.assertRaisesRegex(machine.Failed, r"pages \[55\] .*may not be pressed"):
            self.enter(fake)
        self.assertEqual([state for _, state in self.pressed(fake)], ["title"])

    def test_the_title_is_not_pressed_again_once_the_world_has_been_free(self):
        fake = Game(self.clock, queue=[(2.0, "title")])  # back at the title: a mistake somewhere, not a page to answer
        with self.assertRaisesRegex(machine.Failed, r"pages \[37\] .*may not be pressed.*world was free before"):
            self.enter(fake)
        self.assertEqual([state for _, state in self.pressed(fake)], ["title"])

    def test_the_terminal_is_never_taken_for_the_notice(self):
        fake = Game(self.clock, notices=0, pause_after=1.0)
        with self.assertRaisesRegex(machine.Failed, r"pages \[2, 16, 28\] .*may not be pressed"):
            self.enter(fake)
        self.assertEqual(fake.stray, [])
        self.assertEqual([state for _, state in self.pressed(fake)], ["title"])

    def test_the_logos_are_waited_out_without_pressing(self):
        fake = Game(self.clock, title_at=40.0, load=8.0)
        self.enter(fake)
        self.assertEqual(fake.stray, [])
        self.assertGreaterEqual(self.pressed(fake)[0][0] - fake.t0, 40.0)

    def test_a_game_that_dies_is_reported_and_nothing_more_is_pressed(self):
        fake = Game(self.clock, dies_at=30.0)
        with self.assertRaisesRegex(machine.Failed, "stopped answering"):
            self.enter(fake)
        self.assertEqual(fake.stray, [])

    def test_the_deadline_ends_the_wait_with_no_press(self):
        fake = Game(self.clock, title_at=10_000)
        start = self.clock.now
        with self.assertRaisesRegex(machine.Failed, "before the deadline.*waiting for the title"):
            scenes.enter(fake.ask, self.said.append, start + 30)
        self.assertLess(self.clock.now - start, 31)
        self.assertEqual(fake.presses, [])

    def test_a_game_that_does_not_read_the_controller_gets_one_press_and_an_explanation(self):
        fake = Game(self.clock, reads=False)
        with self.assertRaisesRegex(machine.Failed, "did not read the press"):
            self.enter(fake)
        self.assertEqual(len(fake.presses), 1)

    def test_a_refused_controller_is_reported_with_the_games_words(self):
        fake = Game(self.clock, accepts_hold=False)
        with self.assertRaisesRegex(machine.Failed, "belongs to the VR session"):
            self.enter(fake)
        self.assertEqual(fake.presses, [])

    def test_a_page_that_keeps_ignoring_presses_stops_the_entry(self):
        fake = Game(self.clock, ignore_title=99)
        with self.assertRaisesRegex(machine.Failed, "page 37 ignored 5 presses"):
            self.enter(fake)
        self.assertEqual(len(fake.presses), scenes.TRIES)

    def test_a_mod_that_never_gets_the_menu_command_is_named_after_a_while(self):
        start = self.clock.now
        with self.assertRaisesRegex(machine.Failed, "no `menu` command"):
            scenes.enter(lambda *words: {"ok": False, "why": "no such command"}, self.said.append, start + 120)
        self.assertGreater(self.clock.now - start, scenes.MOD_WAIT)
        self.assertLess(self.clock.now - start, scenes.MOD_WAIT + 2)

    def test_a_game_whose_pipe_and_mod_are_not_up_yet_is_waited_for(self):
        fake = Game(self.clock, ignore_title=0)
        late = {"pipe": self.clock.now + 6, "mod": self.clock.now + 12}

        def ask(*words):
            if self.clock.now < late["pipe"]:
                raise game.NoGame("no game with the mod in process 1")
            if words == ("menu",) and self.clock.now < late["mod"]:
                return {"ok": False, "why": "the host has no such command"}
            return fake.ask(*words)

        self.assertTrue(scenes.enter(ask, self.said.append, self.clock.now + 120)["ok"])
        self.assertEqual(fake.stray, [])

    def test_a_pipe_that_closes_after_it_answered_is_a_dead_game(self):
        fake = Game(self.clock, dies_at=10.0)
        with self.assertRaisesRegex(machine.Failed, "stopped answering"):
            self.enter(fake)

    def test_progress_is_said(self):
        self.run_game()
        self.assertTrue(any("pressed A on page 37" in line for line in self.said))
        self.assertTrue(any("free movement at" in line for line in self.said))


class Rousing(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        patch = mock.patch.object(scenes, "time", self.clock)
        patch.start()
        self.addCleanup(patch.stop)

    def world(self, **settings):
        fake = Game(self.clock, **settings)
        fake.state = "world"
        fake.queue = []
        return fake

    def test_x_then_rb_each_read_and_only_in_a_free_world(self):
        fake = self.world()
        self.assertEqual(scenes.rouse(fake.ask, lambda text: None)["pressed"], ["x", "rb"])
        self.assertEqual([name for _, name, _ in fake.presses], ["x", "rb"])
        self.assertTrue(all(state == "world" for _, _, state in fake.presses))
        self.assertGreaterEqual(fake.presses[1][0] - fake.presses[0][0], scenes.SETTLE)
        self.assertEqual(fake.lost, [])

    def test_a_menu_that_is_open_is_not_pressed(self):
        fake = self.world()
        fake.move("notice")
        with self.assertRaisesRegex(machine.Failed, "menu is open"):
            scenes.rouse(fake.ask, lambda text: None)
        self.assertEqual(fake.presses, [])

    def test_an_unknown_state_is_not_pressed_either(self):
        with self.assertRaisesRegex(machine.Failed, "unknown"):
            scenes.rouse(lambda *words: {"ok": True, "menu_clear": None, "known": False}, lambda text: None)

    def test_a_menu_that_opens_after_x_stops_before_rb(self):
        fake = self.world()
        original = fake.press
        fake.press = lambda button: (original(button), fake.move("notice"))
        with self.assertRaisesRegex(machine.Failed, "after X a menu"):
            scenes.rouse(fake.ask, lambda text: None)
        self.assertEqual([name for _, name, _ in fake.presses], ["x"])

    def test_a_press_the_game_does_not_read_is_reported(self):
        fake = self.world(reads=False)
        with self.assertRaisesRegex(machine.Failed, "did not read the press of X"):
            scenes.rouse(fake.ask, lambda text: None)



class PlayersRoom(unittest.TestCase):
    """The host never calls the player's room free, because the game has it as a scene of its own. A place there that waits for a
    choice, with no page open, is an arrival all the same."""

    def free(self, clear, place, pages=()):
        answers = {("viewpoint", "status"): {"ok": True, "menu_clear": clear}, ("vr", "status"): {"ok": True, "room": {"place": place}}}
        return scenes.free_of_menus(lambda *words: answers[words], {"ok": True, "known": True, "ready": True, "pages": list(pages)})

    def test_a_place_without_a_page_counts(self):
        self.assertIs(self.free(False, 0), True, "place 0 is a place too")
        self.assertIs(self.free(False, None), False, "a walk between two places, or a scene elsewhere")
        self.assertIs(self.free(False, 0, (2, 16, 28)), False, "a menu over it")

    def test_everywhere_else_the_host_decides(self):
        self.assertIs(self.free(True, None), True)
        self.assertIsNone(self.free(None, 0), "unknown stays unknown")


if __name__ == "__main__":
    unittest.main()
