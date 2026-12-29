"""Launcher recommendations using four GPU traces and simulated changes in hardware.

Each test key has the day and a sequence number. The rows contain relative time, stereo pairs, GPU load, memory and image settings.
"""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher import advice, web

SESSIONS = json.loads(Path(__file__).with_name("headset_sessions.json").read_text(encoding="utf-8"))
FIELDS = "own_frames", "frame_generation", "eye_height", "render_scale_percent", "display_period_ns"


def lines(run, faster=1.0, total=16376, **changes):
    """The record of a session as the runner writes it. `faster` is another card: it needs so much less time for the same pairs."""
    out = []
    for setting, rows in SESSIONS[run]:
        for row in rows:
            if setting is None:
                out.append({"at": 1000 + row, "state": "screen", "pairs_per_second": 0, "card": {"used_mb": 9000, "total_mb": total, "busy_percent": 50}})
                continue
            at, pairs, busy, used = row
            spent, need = 10 * busy / max(pairs, 1) / faster, advice.target("mod" if setting[0] else "ofxr", 90)
            now = min(need, 990 / spent) if pairs else 0
            out.append({"at": 1000 + at, "state": "eyes", "panel": False, "first_person": True, "pairs_per_second": now if faster != 1 else pairs,
                        "card": {"used_mb": used, "total_mb": total, "busy_percent": round(spent * now / 10) if faster != 1 else busy},
                        **dict(zip(FIELDS, setting)), **changes})
    return [json.dumps(row) + "\n" for row in out]


def session(run, **changes):
    return advice.read(lines(run, **changes))


def advised(run, at=0, **changes):
    said = advice.advise(session(run, **changes)[at])
    use = said["use"]
    return next(name for name, text in advice.WHY.items() if text == said["why"]), use and (use["mode"], use["quality"], use["scale"])


class HeadsetSessions(unittest.TestCase):
    def test_a_session_is_read_by_what_was_shown(self):
        first, second = session("20261223-000002")
        self.assertEqual([(one["mode"], one["quality"], one["scale"]) for one in (first, second)], [("mod", "detail", 85), ("mod", "detail", 80)])
        self.assertEqual([(one["target"], one["typical"], one["slowest"], one["busy"], one["work"], one["left_mb"]) for one in (first, second)],
                         [(30, 26, 23, 98, 42.2, 1132), (30, 27, 24, 98, 40.8, 1465)])
        self.assertEqual([one["mode"] for one in session("20261223-000003")], ["ofxr", "ofxr"])

    def test_what_he_did_after_a_session_that_drew_too_much_is_what_it_says(self):
        self.assertEqual(advised("20261223-000002"), ("down", ("mod", "detail", 80)))  # 85 % gave 26 pairs: he chose 80 %
        self.assertEqual(advised("20261223-000003"), ("down", ("ofxr", "detail", 80)))  # 100 %

    def test_his_card_is_never_sent_below_detail_at_80(self):
        for run in SESSIONS:
            for seen in session(run):
                with self.subTest(run, scale=seen["scale"]):
                    use = advice.advise(seen)["use"]
                    self.assertTrue(use is None or (use["quality"], use["scale"]) == ("detail", 80) and seen["scale"] > 80)
        self.assertEqual(advised("20261223-000004"), ("short", None))  # 30 pairs mostly, 26 in the heaviest tenth: he keeps it

    def test_a_card_that_rested_is_not_blamed(self):
        self.assertEqual(advised("20261222-000001"), ("rests", None))  # 25 pairs with the card at 77 %: Reflex held them back

    def test_the_cost_at_100_from_the_row_at_80_is_not_less_than_what_it_was(self):
        at_100, at_80 = session("20261223-000003")
        self.assertEqual((at_100["scale"], at_80["scale"]), (100, 80))
        self.assertGreaterEqual(advice.work(at_80, "detail", 100), at_100["work"])
        self.assertGreaterEqual(advice.work(at_100, "detail", 80), at_80["work"])
        at_85, at_80 = session("20261223-000002")
        self.assertGreaterEqual(advice.work(at_80, "detail", 85), at_85["work"])


class OtherCards(unittest.TestCase):
    def test_a_faster_card_is_offered_more_as_long_as_time_and_memory_last(self):
        run = "20261223-000004"
        self.assertEqual(advised(run, faster=1.7, total=32000), ("up", ("mod", "detail", 100)))
        self.assertEqual(advised(run, faster=1.35, total=32000), ("up", ("mod", "detail", 85)))
        self.assertEqual(advised(run, faster=1.24, total=32000), ("holds", None))
        self.assertEqual(advised(run, faster=1.7, total=16000), ("memory", None))

    def test_a_weaker_card_is_offered_a_smaller_size(self):
        run = "20261223-000004"
        self.assertEqual(advised(run, faster=.65), ("down", ("mod", "balanced", 80)))
        self.assertEqual(advised(run, faster=.95, total=15400), ("short", None))
        self.assertEqual(advised(run, faster=.95, total=12300)[1], ("mod", "balanced", 80))

    def test_without_made_pictures_it_counts_half_the_refresh_and_names_the_way_out(self):
        self.assertEqual([advice.target(mode, hz) for mode, hz in (("mod", 90), ("mod", 72), ("mod", 120), ("ofxr", 90), ("none", 90), ("none", 120))],
                         [30, 36, 30, 30, 45, 60])
        seen = dict(mode="none", quality="detail", scale=80, one_eye=False, seconds=600, target=45, typical=36, slowest=31, busy=97, work=32.0,
                    left_mb=3000, total_mb=16376)
        said = advice.advise(seen)
        self.assertEqual((said["use"], said["args"]["target"], said["args"]["less"]), ({"mode": "mod", "quality": "detail", "scale": 80}, 45, 30))
        fast = advice.advise({**seen, "typical": 45, "slowest": 45, "work": 13.0, "busy": 60, "left_mb": 12000, "total_mb": 32000})
        self.assertEqual(fast["use"], {"mode": "none", "quality": "standard", "scale": 90})
        self.assertIsNone(advice.advise({**seen, "target": 36, "typical": 33, "slowest": 30})["use"])  # at 72 Hz the made ones need as many

    def test_too_short_a_session_one_eye_and_a_broken_record_say_nothing(self):
        self.assertEqual(advice.last({"20261223-000004": session("20261223-000004")[:0], "20261222-000001": []}), (None, None))
        self.assertEqual(advice.advise(None)["why"], advice.WHY["unknown"])
        self.assertEqual(advised("20261223-000004", one_eye=True), ("one_eye", None))
        self.assertEqual(session("20261223-000004", own_middle="made: the whole eye, 2688 x 3024"), [])  # "Sharper all over" costs the card more
        self.assertEqual(session("20261223-000004", own_middle="made"), session("20261223-000004"))
        whole = lines("20261223-000004")
        self.assertEqual(advice.read(["not a row\n", "[1]\n", '{"at": 1}\n', *whole, whole[-1][:40]]), advice.read(whole))
        self.assertEqual(advice.read(lines("20261223-000004", display_period_ns=33_333_333)), [])  # OFXR's first seconds


class Held(unittest.TestCase):
    known = {run: session(run) for run in SESSIONS}

    def test_a_setting_he_played_is_measured_and_another_is_calculated(self):
        held = lambda *setting: (lambda said: said and (said["pairs"], said["target"], said["how"], said["day"]))(advice.held(self.known, *setting))
        self.assertEqual(held("mod", "detail", 80), (26, 30, "measured", "20261223"))
        self.assertEqual(held("ofxr", "detail", 100), (26, 30, "measured", "20261223"))
        pairs, need, how, _ = held("none", "detail", 80)
        self.assertEqual((need, how), (45, "calculated"))
        self.assertLess(pairs, 30)
        self.assertGreater(pairs, held("none", "standard", 100)[0])
        self.assertIsNone(advice.held({}, "mod", "detail", 80))
        only_none = {"20261224-100000": [dict(self.known["20261223-000004"][0], mode="none", target=45)]}
        self.assertIsNone(advice.held(only_none, "mod", "detail", 80))  # what the made pictures add there, nobody has measured


class Kept(unittest.TestCase):
    def test_each_finished_record_is_read_once_and_none_while_he_plays(self):
        with tempfile.TemporaryDirectory() as folder:
            lab = Path(folder)
            record = lab / "evidence/game/20261223-000004/headset.jsonl"
            record.parent.mkdir(parents=True)
            record.write_text("".join(lines("20261223-000004")), encoding="utf-8")
            sessions = advice.Sessions(lab)
            self.assertEqual(sessions.look(playing=True), {})
            self.assertIsNone(sessions.thread)
            sessions.look(playing=False)
            sessions.thread.join(20)
            self.assertEqual(sessions.look(playing=False)["20261223-000004"][0]["slowest"], 26)
            record.write_text("", encoding="utf-8")
            again = advice.Sessions(lab)
            self.assertEqual(again.look(playing=False)["20261223-000004"][0]["slowest"], 26)
            self.assertIsNone(again.thread)
            (lab / advice.KEPT).write_text('{"form": 0, "sessions": {"20261223-000004": 1}}', encoding="utf-8")
            self.assertEqual(advice.Sessions(lab).found, {})


class Words(unittest.TestCase):
    def test_every_line_has_a_portuguese_one_with_the_same_places(self):
        copy = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        for text in advice.WHY.values():
            with self.subTest(text):
                self.assertIn(text, copy)
                self.assertEqual(sorted(web.re.findall(r"\{\w+\}", text)), sorted(web.re.findall(r"\{\w+\}", copy[text])))
