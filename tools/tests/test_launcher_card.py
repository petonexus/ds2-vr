"""The strip "Your GPU" of the launcher's page, and the check that moves the render scale there and back in the headset. The game is
a stand-in: nothing here opens it."""
import json
import sys
import time
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import test_launcher
import test_launcher_advice
import test_launcher_page
from launcher import advice, check, fit, web

RUN = "20261223-000004"
KNOWN = {run: advice.read(test_launcher_advice.lines(run)) for run in ("20261223-000002", "20261223-000003", RUN)}


def page_state(sessions, scales=(60, 80)):
    kept = {"version": 4, "render_scale_percent": scales[0], "own_render_scale_percent": scales[1]}
    return {"advice": json.loads(json.dumps(advice.shown(sessions))), "fit": {"settings": fit.listed(kept), "locked": False}}


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    def said(self, steps, state):
        setup = f"Object.assign(state, {json.dumps(state)}); state.ofxr = {{available: true, direct: true}};"
        return test_launcher_page.Script.run_page(self, """
          const now = () => ['lastheld', 'advice', 'heldpairs', 'heldhow'].map(id => element(id).textContent);
          const link = () => element('link').textContent;""" + steps, setup=setup)

    def test_every_line_of_the_rule_shows_without_a_fault_of_the_page(self):
        seen = dict(KNOWN[RUN][0])
        faster = advice.read(test_launcher_advice.lines(RUN, faster=1.7, total=32000))
        for name, sessions in {"unknown": {}, "short": KNOWN, "down": {"20261223-000002": KNOWN["20261223-000002"]}, "up": {RUN: faster},
                               "one_eye": {RUN: [{**seen, "one_eye": True}]}, "rests": {RUN: [{**seen, "busy": 70}]},
                               "made": {RUN: [{**seen, "mode": "none", "target": 45}]}}.items():
            with self.subTest(name):
                link, words = self.said("console.log(JSON.stringify([link(), now()]));", page_state(sessions))
                self.assertEqual(link, "")
                self.assertTrue(words[1])
                self.assertNotRegex("".join(words), r"[{}]|undefined|NaN|Invalid")

    def test_the_cost_follows_the_kind_the_size_and_the_scale_that_are_chosen(self):
        said = self.said("""
          const said = [now()];
          element('mode-none').onclick();
          said.push(now());
          element('mode-mod').onclick();
          element('size-balanced').onclick();
          said.push(now());
          element('size-standard').onclick();
          said.push(now());
          console.log(JSON.stringify(said));""", page_state(KNOWN, scales=(80, 80)))
        self.assertEqual(said[0][0], "December 23 · Native Framegen, Detail, 80%. Typically 30 real pairs/s, dropping to 26 under load. Target 30 pairs/s.")
        self.assertEqual(said[0][2:], ["26 of 30", "real pairs/s under load. Measured on December 23."])
        self.assertRegex(said[1][2], r"^about \d\d of 45$")
        self.assertIn("Conservative estimate based on December 23", said[1][3])
        self.assertEqual(said[2][2], "about 30 of 30")
        self.assertEqual(said[3][2], "26 of 30")  # Maximum is Detail with made pictures

    def test_the_last_check_is_told_without_a_word_on_the_room_left(self):
        checked = dict(day="20261224", first=80, second=100, at_first=30, at_second=30, target=30, growth=None)
        state = page_state(KNOWN)
        state["advice"]["checked"] = checked
        steps = "show({...state, check: ''}); console.log(JSON.stringify(element('checked').textContent));"
        self.assertEqual(self.said(steps, state), "December 24 · Stationary test. 30 real pairs/s at 80% and 30 at 100%. Target 30 pairs/s. GPU headroom is unknown.")
        self.assertEqual(self.said(steps.replace("check: ''", "check: 'GPU measurement starts when you enter the world on foot.'"), state),
                         "GPU measurement starts when you enter the world on foot.")

    def test_the_cost_follows_the_slider_before_it_is_let_go(self):
        text = self.said("""
          const input = element('picture').children[0].children[1].children[0];
          input.value = '100';
          input.oninput();
          console.log(JSON.stringify(element('heldpairs').textContent));""", page_state(KNOWN))
        self.assertRegex(text, r"^about 2\d of 30$")

    def test_use_this_sets_what_the_line_says_and_only_on_a_click(self):
        steps = """
          const kept = () => calls.filter(call => ['/api/choice', '/api/fit'].includes(call.path)).map(call => JSON.parse(call.options.body));
          await refresh();
          const before = [kept().length, element('useit').hidden, element('useit').disabled];
          await element('useit').onclick();
          console.log(JSON.stringify([before, kept(), element('useit').disabled]));"""
        state = page_state({"20261223-000002": KNOWN["20261223-000002"]}, scales=(60, 85))
        self.assertEqual(self.said(steps, state), [[0, False, False], [{"mode": "mod", "quality": "detail"},
                                                                       {"key": "own_render_scale_percent", "value": 80}], False])
        for change in ({"fit": {**state["fit"], "locked": True}}, page_state(KNOWN)):
            self.assertTrue(self.said("console.log(JSON.stringify(element('useit').hidden));", {**state, **change}))
        self.assertTrue(self.said("console.log(JSON.stringify(element('useit').disabled));", {**state, "fit": page_state({}, (60, 80))["fit"]}))

    def test_nobody_can_tick_the_check_before_the_game_has_shown_that_the_scale_always_comes_back(self):
        page = web.PAGE.read_text(encoding="utf-8")
        self.assertIn('id="measurerow" hidden>', page)
        self.assertEqual(page.count("measurerow"), 1)  # and no script shows it

    def test_the_check_goes_with_the_click_that_opens_and_is_told_before(self):
        said = self.said("""
          element('begin').onclick();
          await element('confirm').onclick();
          element('measure').checked = true;
          element('begin').onclick();
          const question = element('ask').textContent;
          await element('confirm').onclick();
          console.log(JSON.stringify([question, sent().map(one => one.measure ?? false)]));""", page_state(KNOWN))
        self.assertIn("look around slowly for three minutes", said[0])
        self.assertEqual(said[1], [False, True])


class Game:
    """A game in the headset: a clock that only `sleep` moves, one scale, and what happens at a time."""

    def __init__(self, scale=80, own=True):
        self.now, self.scale, self.own, self.asked, self.events, self.alive = 1000.0, scale, own, [], {}, True
        self.eyes = dict(ok=True, state="eyes", first_person=True, panel=False, one_eye=False)

    def sleep(self, seconds):
        self.now += seconds
        for at in [at for at in self.events if at <= self.now]:
            self.events.pop(at)()

    def ask(self, *words):
        if not self.alive:
            return {"ok": False, "why": "no game"}
        if words == ("view", "pair"):
            return {"pulse": {"viewport": [0, 0, 2 * self.scale, self.scale]}}
        if words[:2] == ("panel", "set"):
            self.asked.append((self.now, words[2], words[3]))
            self.scale = int(words[3])
            return {"ok": True}
        return {**self.eyes, "own_frames": self.own, "render_scale_percent": self.scale}


class Check(test_launcher.Folder):
    def check(self, game):
        return check.Check(self.lab, RUN, game.ask, lambda: game.alive, sleep=game.sleep, clock=lambda: game.now).go()

    def test_it_goes_there_and_back_in_under_three_minutes_and_leaves_the_scale_as_it_was(self):
        for scale, second in ((80, 100), (100, 80)):
            game = Game(scale)
            self.assertIn("Measurement complete.", self.check(game))
            visits = json.loads((self.lab / check.RESULT).read_text())["visits"]
            self.assertEqual([visit[0] for visit in visits], [scale, second, second, scale])
            self.assertEqual(game.scale, scale)
            self.assertFalse((self.lab / check.MARKER).exists())  # or put_back would undo what he picks later in this session
            self.assertLess(game.now - 1000, 180)
            self.assertTrue(all(ended - began >= 20 for _, began, ended, _ in visits))
            self.assertEqual([drawn for *_, drawn in visits], [[2 * share, share] for share in (scale, second, second, scale)])

    def test_a_menu_a_moved_slider_and_a_refusal_end_it_with_the_scale_put_back(self):
        def moved(game):
            game.scale = 65
        for what, happens, left in (("panel", lambda game: game.eyes.update(panel=True), 80), ("slider", moved, 65),
                                    ("loading", lambda game: game.eyes.update(state="screen"), 80)):
            with self.subTest(what):
                game = Game()
                game.events[1090] = lambda: happens(game)  # in a visit to 100 %
                self.assertIn("stopped", self.check(game))
                self.assertEqual(game.scale, left)
                self.assertFalse((self.lab / check.RESULT).exists() or (self.lab / check.MARKER).exists())

    def test_it_waits_for_him_and_never_starts_with_one_eye(self):
        game = Game()
        game.eyes["state"] = "screen"
        game.events[1200] = lambda: game.eyes.update(state="eyes")
        self.check(game)
        self.assertGreaterEqual(game.asked[0][0], 1200 + check.CALM)
        game = Game()
        game.eyes["one_eye"] = True
        self.assertIn("GPU measurement is unavailable", self.check(game))
        self.assertEqual(game.asked, [])

    def test_a_game_that_ends_in_the_middle_gets_his_scale_back_in_the_kept_settings(self):
        for own, key in ((True, "own_render_scale_percent"), (False, "render_scale_percent")):
            game = Game(own=own)
            game.events[1090] = lambda: setattr(game, "alive", False)
            self.check(game)
            test_launcher.write(self.lab / "fit.json", {"version": 4, "camera_height_cm": 3, "render_scale_percent": 100, "own_render_scale_percent": 100})
            check.put_back(self.lab)
            kept = fit.values(json.loads((self.lab / "fit.json").read_text()))
            other = {"own_render_scale_percent", "render_scale_percent"} - {key}
            self.assertEqual((kept[key], kept[other.pop()], kept["camera_height_cm"]), (80, 100, 3))
            self.assertFalse((self.lab / check.MARKER).exists())
        test_launcher.write(self.lab / check.MARKER, {"key": key, "value": 80, "tried": 100})
        test_launcher.write(self.lab / "fit.json", {"version": 4, key: 70})
        check.put_back(self.lab)  # he moved it since: his stays
        self.assertEqual(fit.values(json.loads((self.lab / "fit.json").read_text()))[key], 70)

    def record(self, spent, clocks=(2700,) * 4, sizes=(80, 100, 100, 80)):
        """A session with a check in it: `spent` ms of card for a pair in each visit, at these clocks and sizes drawn. The card is full
        from 33 ms on, and then the pairs fall."""
        rows, visits, at = [], [], 5000
        for scale, work, mhz, size in zip((80, 100, 100, 80), spent, clocks, sizes):
            visits.append([scale, at + 10, at + 30, size and [2 * size, size]])
            rows += [{"at": at + second, "state": "eyes", "panel": False, "first_person": True, "pairs_per_second": min(30, 980 / work), "own_frames": True, "eye_height": 2016,
                      "render_scale_percent": scale, "display_period_ns": 11111111, "card": {"used_mb": 9000, "total_mb": 16376, "busy_percent": min(98, round(3 * work)), "mhz": mhz}}
                     for second in range(0, 32, 2)]
            at += 32
        test_launcher.write(self.lab / "evidence/game" / RUN / "headset.jsonl", "".join(json.dumps(row) + "\n" for row in rows))
        test_launcher.write(self.lab / check.RESULT, {"run": RUN, "visits": visits})
        return (check.learned(self.lab) or {}).get("growth")

    def test_a_scale_check_keeps_the_measured_72_hz_target_and_rejects_mixed_rates(self):
        self.record((36, 40.5, 40.5, 36))
        path = self.lab / "evidence/game" / RUN / "headset.jsonl"
        data = [dict(json.loads(row), display_period_ns=13_888_889, pair_limit_hz=24) for row in path.read_text(encoding="utf-8").splitlines()]
        path.write_text("".join(json.dumps(row) + "\n" for row in data), encoding="utf-8")
        self.assertEqual(check.learned(self.lab)["target"], 24)
        data[-2]["pair_limit_hz"] = 36
        path.write_text("".join(json.dumps(row) + "\n" for row in data), encoding="utf-8")
        self.assertIsNone(check.learned(self.lab))

    def test_a_scale_check_with_an_external_layer_cannot_define_a_native_target(self):
        self.record((36, 40.5, 40.5, 36))
        self.assertEqual(check.learned(self.lab)["target"], 30)
        path = self.lab / "evidence/game" / RUN / "headset.jsonl"
        data = [json.loads(row) for row in path.read_text(encoding="utf-8").splitlines()]
        data[-2].update(own_frames=False, frame_generation=True)
        path.write_text("".join(json.dumps(row) + "\n" for row in data), encoding="utf-8")
        self.assertIsNone(check.learned(self.lab))

    def test_what_grew_is_read_from_both_halves_and_a_place_that_changed_counts_for_nothing(self):
        least, most = self.record((36, 40.5, 40.5, 36))
        self.assertAlmostEqual(least, .125 / .5625, delta=.02)
        self.assertEqual(most, check.SEEN)  # one easy place never makes the rule bolder than what was seen in the headset
        seen = KNOWN[RUN][0]
        self.assertLess(advice.work(seen, "detail", 100, (least, most)), advice.work(seen, "detail", 100))
        self.assertIsNone(self.record((34, 48, 48, 46)))
        self.assertIsNone(self.record((40, 36, 36, 40)))
        (self.lab / check.RESULT).unlink()
        self.assertIsNone(check.learned(self.lab))

    def test_with_room_to_spare_the_pairs_are_told_and_nothing_is_said_of_what_more_pixels_cost(self):
        """As on 24 December in the simulator: 24 ms at both scales, 30 pairs."""
        full = (36, 40.5, 40.5, 36)
        _, most = self.record(full, clocks=(2000, 2700, 2700, 2000))
        self.assertGreater(most, .6)  # a slower clock at the smaller size: less work, and not a cheap larger size
        for unknown in (dict(clocks=(None,) * 4), dict(sizes=(80,) * 4), dict(sizes=(None,) * 4)):
            self.assertIsNone(self.record(full, **unknown), unknown)
            self.assertEqual(check.learned(self.lab)["at_second"], 24)
        self.assertIsNone(self.record((24.06, 24.6, 24.6, 24)))
        told = check.learned(self.lab)
        self.assertEqual({key: told[key] for key in ("day", "first", "second", "at_first", "at_second", "target", "growth")},
                         dict(day="20261223", first=80, second=100, at_first=30, at_second=30, target=30, growth=None))


class Opening(test_launcher.Served):
    open_at = test_launcher.Opening.open_at

    def test_it_measures_only_when_asked_and_takes_the_running_game(self):
        self.assertFalse(self.open_at(measure=1)["ok"])
        self.assertEqual(self.open_at(measure=False), {"ok": True})
        self.assertIsNone(self.launcher.checking)
        self.assertEqual(self.launcher.checked, "")

    def test_the_check_ends_with_the_game_and_its_words_reach_the_page(self):
        self.assertEqual(self.open_at(measure=True), {"ok": True})
        self.assertEqual(self.state()["check"], "GPU measurement starts when you enter the world on foot.")
        active = json.loads((self.lab / "active.json").read_text())
        test_launcher.write(self.lab / "active.json", {**active, "child": {**test_launcher.LIVE, "run": RUN}})
        self.calls.answers[("game", "vr", "status")] = {"ok": True, "state": "screen"}
        until = time.monotonic() + 5
        while ("game", "vr", "status", "--pid", str(test_launcher.LIVE["pid"])) not in self.calls.asked and time.monotonic() < until:
            time.sleep(.01)
        self.calls.process.end()
        self.launcher.checking.join(6)
        self.assertEqual(self.launcher.checked, "The game closed before GPU measurement finished.")

    def test_the_record_is_not_read_while_he_plays(self):
        test_launcher.write(self.lab / "evidence/game" / RUN / "headset.jsonl", "".join(test_launcher_advice.lines(RUN)))
        test_launcher.write(self.lab / "active.json", {"words": "w", "end": time.time() + 3600, "child": {**test_launcher.LIVE, "run": RUN}})
        self.assertIsNone(self.state()["advice"]["seen"])
        self.assertIsNone(self.launcher.sessions.thread)
        (self.lab / "active.json").unlink()
        self.state()
        self.launcher.sessions.thread.join(20)
        self.assertEqual(self.state()["advice"]["seen"]["scale"], 80)
