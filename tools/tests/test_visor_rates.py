"""A simulator and a game with independent display, camera, presentation and graphics counters."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gpu_meter
import stage as stages


class RatesPlayer:
    def __init__(self, case, fault="", original=90):
        import visor_rates
        self.fault, self.hz, self.triple, self.scale = fault, original, True, None
        self.seconds, self.frames, self.pairs, self.made, self.repeats, self.work = 0., 0., 0., 0., 0., 0.
        self.hist = [0.] * 8
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        stage = self.stage
        stage.context = {"scene": "slope-2"}
        stage.state.side_effect = lambda: {"pid": 71, "endFrames": round(self.frames)}
        stage.clock = lambda: self.seconds
        stage.pause.side_effect, stage.ask.side_effect, stage.sim.side_effect = self.advance, self.ask, self.sim
        def stop(reason): raise stages.Unknown(reason)
        def expect(ok, reason):
            if not ok: raise stages.Failed(reason)
        stage.unknown.side_effect, stage.expect.side_effect = stop, expect
        meter = mock.Mock(read=lambda: {"used_mb": (15600 if self.hz == 80 and fault == "full" else 13700),
                                       "busy_percent": 70, "total_mb": 16376})
        def read():
            if self.fault == "blind": return {}
            return {(71, 0, "3D"): self.work * 10000, (9, 0, "3D"): self.work * 9000}, self.seconds, 0
        for patch in (mock.patch.object(gpu_meter, "meter", meter), mock.patch.object(visor_rates, "CardTime", lambda: mock.Mock(read=read)),
                      mock.patch.dict(os.environ, {"DS2VR_TRIAL_RATE_VISITS": "2",
                                                   "DS2VR_TRIAL_RATES": "90x3,72x2,72x3,80x3,120x4"})):
            patch.start()
            case.addCleanup(patch.stop)

    def every(self):
        return 3 if self.hz == 72 and self.triple and self.fault != "ignored" else {72: 2, 80: 3, 90: 3, 120: 4}[self.hz]

    def rate(self):
        return self.hz / self.every() - (3 if self.hz == 120 and self.fault == "late" else 0)

    def advance(self, seconds):
        self.seconds += seconds
        pairs = self.rate() * seconds
        frames = self.hz * seconds
        self.frames += frames
        self.made += frames - pairs
        self.pairs += pairs
        self.work += pairs * 20
        if self.fault == "repeat" and self.hz == 80: self.repeats += frames / 8
        self.hist[self.every() + (2 if self.hz == 120 and self.fault == "wrong pulses" else 0)] += pairs

    def sim(self, *lines):
        for line in lines:
            if line.startswith("refresh "): self.hz = int(line.split()[1])

    def ask(self, *words):
        if words[:2] == ("vr", "triple72"):
            if len(words) == 3: self.triple = words[2] == "1"
            return {"ok": True, "triple72": self.triple}
        if words[:2] == ("vr", "share"):
            if len(words) == 3: self.scale = None if words[2] == "auto" else int(words[2])
            return {"ok": True, "chosen": self.scale is not None, "eye_percent": self.scale or 80}
        assert words == ("vr", "status"), words
        pair = round(self.pairs)
        return {"state": "eyes", "display_period_ns": round(1e9 / self.hz), "pair_limit_hz": round(self.hz / self.every()),
                "picture_form": "sharp", "eye_percent": self.scale or 80, "sharpness_percent": 0, "frame_generation": False,
                "own_frames": True, "own_frames_off": "", "own_pace": "the mod's", "own_made": round(self.made),
                "pairs": pair, "frames": round(self.frames), "frames_repeated": round(self.repeats), "own_gaps": 0,
                "stereo_unique": pair, "xr_failures": 0, "flat_or_fading": 0, "interval_errors": 0, "invalid_projection": 0,
                "card_busy_percent": 68, "game_memory": {"game_draws_percent": 63, "paging_percent": 0},
                "display_pulses": {"new_every": list(map(round, self.hist))},
                "pair_load": {"last_pair": pair, "last_pairs": [[round(1e6 / self.rate()), 1, 1, 1]] * min(pair, 64)}}

    def notes(self):
        return {key: value for call in self.stage.note.call_args_list for key, value in call.kwargs.items()}


class Rates(unittest.TestCase):
    def test_both_orders_all_five_actual_display_and_camera_rates(self):
        game = RatesPlayer(self, original=80)
        import visor_rates
        visor_rates.run(game.stage)
        rows = game.notes()["visits"]
        order = ["90x3", "72x2", "72x3", "80x3", "120x4"]
        self.assertEqual([row["mode"] for row in rows], order + order[::-1])
        for row in rows:
            hz, every = map(int, row["mode"].split("x"))
            self.assertAlmostEqual(row["pairs_per_s"], hz / every, delta=.1)
            self.assertAlmostEqual(row["display_hz"], hz, delta=.2)
            self.assertAlmostEqual(row["card_ms"], 20, delta=.1)
            self.assertEqual(row["peak_mb"], 13700)
            self.assertTrue(row["passed"])
        self.assertEqual((game.hz, game.triple, game.scale), (80, True, None))
        self.assertFalse(game.stage.arrived.called)
        self.assertFalse(game.stage.look.called)

    def test_one_bad_mode_is_not_tested_and_cannot_hide_other_modes(self):
        for fault, mode in (("ignored", "72x3"), ("late", "120x4"), ("wrong pulses", "120x4"), ("repeat", "80x3")):
            with self.subTest(fault):
                game = RatesPlayer(self, fault)
                import visor_rates
                with self.assertRaises(stages.Failed): visor_rates.run(game.stage)
                self.assertEqual([k for k, v in game.notes()["tested"].items() if not v], [mode])
                self.assertEqual((game.hz, game.triple, game.scale), (90, True, None))

    def test_no_card_or_too_full_stops_and_puts_back_a_held_size(self):
        for fault in ("blind", "full"):
            with self.subTest(fault):
                game = RatesPlayer(self, fault)
                game.scale = 90
                import visor_rates
                with self.assertRaises(stages.Unknown): visor_rates.run(game.stage)
                self.assertEqual((game.hz, game.triple, game.scale), (90, True, 90))
                self.assertNotIn("tested", game.notes())


if __name__ == "__main__":
    unittest.main()
