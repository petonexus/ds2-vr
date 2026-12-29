"""One eye in motion. Count intervals on the display clock and keep the visit before this one out of its numbers."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import gpu_meter
import one_eye_faults
import one_eye_share
import one_eye_trial
import picture_sharp
import stage as stages
from fake_one_eye import BesidePlayer, FormsPlayer


class Moving(BesidePlayer):
    def __init__(self, hitches=0, period=11_111_111, changes=False, scene="slope-2", issue=None):
        super().__init__()
        self.hitches, self.period, self.watches = hitches, period, changes
        self.scene, self.issue = scene, issue
        self.stage.context.update(scene=scene, scene_sha256="96e3dc06ef3dc4a1c2b9353379d404e9949443e3e95af76f65eb1c98d8eeb071")
        self.stage.first = {"runtime":"xr-sim", "sim_pid":425}
        self.stage.pid, self.stage.reload = 425, mock.Mock()
        self.stage.folder = self.stage.sim_folder / "trials" / "001-oneeye"
        self.began, self.tracking, self.driving, self.gas = None, False, False, []

    def stick(self, x, y, side="l"):
        if y > 0: self.began = self.time
        self.driving = bool(y)
        super().stick(x, y, side)

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("trigger r pull "):
                self.began = self.time
                self.gas.append(int(line.split()[-1]))
        super().simulate(*lines)

    def elapsed(self):
        return 0 if self.began is None else self.time-self.began

    def answer(self, *words, patience=20):
        board, truck = self.scene == "open-ground", self.scene == "vehicle"
        t = self.elapsed()
        if words == ("arms",):
            action = 14 if board or truck else 1
            if self.issue == "pose" and t > .12: action = 12
            return {"held":{"action":action, "board":board}}
        if words == ("menu",): return {"known":True,"ready":True,"pages":[]}
        if words == ("pad","status"):
            return {"rt":255 if self.gas and t < self.gas[-1]/1000 and self.issue!="no_pad" else 0, "lt":0}
        if words in (("path","start"),("path","stop")):
            self.tracking = words[-1]=="start"
            return {"ok":True}
        if words == ("path","marks","latest"):
            if self.issue == "pipe" and t > .12: raise stages.Broken("read interrupted")
            distance = min(t,.7)*1.15 if board else t*1.45
            if self.issue == "jump" and t>.1: distance += 8
            if self.issue in ("frozen","vertical","camera"): distance = 0
            root = [-2500.8 + distance + (8 if self.issue=="wrong_start" else 0), -875.39,
                    132.82 + (t if self.issue=="vertical" else 0)]
            frame = 1+round(30*(self.began if self.issue=="stale" and self.began is not None else self.time))
            return dict(recording=self.tracking, frames=[[frame,frame*33.33]+[0]*18+root+[1,0,0,0,0,1]],
                        marks=[[frame*33,frame,root[0]+(t if self.issue=="camera" else 0),root[1],root[2]+1.6]])
        found = super().answer(*words, patience=patience)
        if words != ("vr", "status"): return found
        pairs = found["pairs"]
        if board and t > 0 and self.issue == "boundary":
            found["one_eye_single"] -= 1
        n = int(self.hitches * self.time) if self.form == 2 else 0
        # Old hitches must be subtracted. The top-16 list can drift by a millisecond each time it is read.
        return found | {"state": "eyes", "display_period_ns": self.period, "one_eye": self.form == 2,
                        "first_person":True, "board_visit":(5 if self.issue=="remount" and t>.12 else 4) if board else 0,
                        "board_submission_exit_tick":0, "panel":False, "vehicle_fade":{"driver":{"camera_set":182 if truck else 177}},
                        "own_pace":"the mod's", "eye_width":1792, "eye_height":2016, "sharpness_percent":0,
                        "one_eye_skipped":0, "xr_failures":0, "invalid_projection":0,
                        "picture_whole":{"on":self.form==2, "refused":False, "ended_full":0, "begun":1},
                        "one_eye_larger_anew": pairs // 30 if self.form == 2 else 0,
                        "display_pulses": {"new_every": [0, 0, 0, pairs - n, 0, 20 + n, 1, 0]},
                        "hitches": [{"tick_ms": round(self.time) % 2, "shown_gap_ms": 60}]}


class Surfaces(unittest.TestCase):
    def visit(self, scene, issue=None, *, part="surfaces", form=2, scale=80, mb=13200):
        game = Moving(scene=scene, issue=issue)
        game.stage.folder.mkdir(parents=True)
        if scene == "interior":
            game.stage.context["scene_sha256"] = "ccbfebe0feedd64d7fe0d123022ad546de5242dcd02acd2b4ef6c38652e78176"
        game.form, game.single, game.percent = form, int(form == 2), scale
        answer = game.answer

        def tell(*words, **kwargs):
            row = answer(*words, **kwargs)
            if words == ("vr", "status"):
                close = scene == "field-07" or scene == "interior" and game.stage.stick.call_count >= 4
                row["ride_offer"] = "terminal_tap" if close and not issue else ""
                row["views_sent"] = 1 if form == 2 else 2
                row["two_view_pairs"] = row["pairs"] if form == 4 else 0
                if part == "calibrated":
                    known = issue != "unknown_arm" and any(any(s.startswith("hand l to grip ") for s in c.args)
                                                          for c in game.stage.sim.call_args_list)
                    row["one_eye_limbs"] = dict(arms=0, body=0, seen=28) if known else dict(arms=-1, body=-1, seen=0)
                if form == 4:
                    row["one_eye_both"] = row["one_eye_made"] = 0
                if issue == "both": row["views_sent"] = 2
                if issue == "single": row["views_sent"] = 1
                if issue == "gap": row["two_view_pairs"] = row["pairs"]
                if issue == "scale": row["eye_percent"] = 90
            return row

        game.stage.ask.side_effect = tell
        env = {"DS2VR_TRIAL_PART": part, "DS2VR_TRIAL_FORM": str(form), "DS2VR_TRIAL_SCALE": str(scale)}
        with mock.patch.dict(os.environ, env), mock.patch.object(gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": mb})):
            one_eye_faults.run(game.stage)
        self.assertEqual(game.changes, 0)
        self.assertTrue(game.stage.context["restore_private_scene"])
        self.assertFalse(game.tracking)
        return game

    def test_head_motion_and_one_board_pulse(self):
        for scene, names in (("open-ground", ("trees", "parked", "ride")), ("field-07", ("terminal", "lean"))):
            game = self.visit(scene)
            self.assertEqual(game.gas, [770] if scene == "open-ground" else [])
            for name in names:
                for eye in ("left", "right"):
                    self.assertEqual(len(list(game.stage.folder.glob(f"{name}_f*_{eye}.png"))), 10)

    def test_wrong_place_or_no_real_single_view(self):
        for scene, issue in (("field-07", "absent"), ("open-ground", "wrong_start"), ("open-ground", "both")):
            with self.assertRaises(stages.Unknown):
                self.visit(scene, issue)

    def test_approach_and_lean_keep_the_terminal_in_front_without_opening_a_menu(self):
        game = self.visit("interior")
        self.assertEqual(game.stage.stick.call_args_list, [mock.call(0, 1), mock.call(0, 0)] * 2)
        self.assertIn(mock.call("head to .16 1.7 0 200 0 0 480"), game.stage.sim.call_args_list)
        self.assertFalse(game.stage.press.called or game.gas or game.driving)
        with self.assertRaises(stages.Unknown):
            self.visit("interior", "absent")

    def test_shade_and_arm_in_both_fields_use_one_short_pulse_for_either_form(self):
        for part, yaw, pitch in (("shadow", -66, -40), ("overlap", 18, -52), ("sleeve", -18, -52)):
            for form in (2, 4):
                with self.subTest(part=part, form=form):
                    game = self.visit("open-ground", part=part, form=form, scale=100 if form == 2 else 80)
                    self.assertEqual(game.gas, [770])
                    self.assertIn(mock.call(yaw=yaw, pitch=pitch), game.stage.head.call_args_list)
                    self.assertEqual(len(list(game.stage.folder.glob("ride_f*_right.png"))), 10)
                    self.assertEqual(len(list(game.stage.folder.glob("*.png"))), 40)
                    self.assertFalse(game.stage.press.called or game.stage.stick.called)

    def test_control_cannot_change_cost_or_lose_the_budget(self):
        for case in (dict(mb=0), dict(mb=15600), dict(issue="gap"), dict(issue="scale"), dict(form=4, issue="single")):
            with self.subTest(case=case), self.assertRaises((stages.Unknown, stages.Failed)):
                self.visit("open-ground", part="sleeve", **case)

    def test_a_learned_arm_is_required_before_this_pulse(self):
        game = self.visit("open-ground", part="calibrated")
        self.assertEqual(game.gas, [770])
        self.assertIn(mock.call(yaw=-18, pitch=-52), game.stage.head.call_args_list)
        self.assertFalse(game.stage.stick.called or game.stage.press.called)
        samples = [call.kwargs["surfaces"] for call in game.stage.note.call_args_list if "surfaces" in call.kwargs][-1]
        for name in ("parked", "ride"):
            self.assertTrue(all(row["arms"] == 0 and row["body"] == 0 for row in samples[name]["limbs"]))
        with self.assertRaises(stages.Unknown):
            self.visit("open-ground", part="calibrated", issue="unknown_arm")


class Activation(unittest.TestCase):
    def observe(self, scale, issue=""):
        game = Moving()
        answer = game.answer
        began, held = None, False

        def respond(*words, **kwargs):
            nonlocal began, held
            if words == ("get",):
                return {"ok": True, "values": {"picture.form": game.form, "card.grant": 0, "card.others": 0}}
            if words == ("vr", "share"):
                return {"ok": True, "chosen": held, "eye_percent": game.percent}
            row = answer(*words, **kwargs)
            if words[:2] == ("vr", "share"):
                held = words[2] != "auto"
                return row | {"chosen": held, "eye_percent": game.percent}
            if words[:2] == ("set", "picture.form"):
                began, game.waits = game.time, False
            if words != ("vr", "status"):
                return row
            active = game.form == 2
            age = game.time - began if active else 0.
            on = active and age >= .3
            single = on and age >= .6 and issue != "never"
            stopped = issue == "drop" and age >= 1.15
            n = row["pairs"] - round((began + .6) * 30) if single else 0
            n -= int(stopped)
            reserve = 730 if active and age < .9 or not active and issue == "reserve" and game.changes else 0
            memory = {"used_mb": 8700, "budget_mb": 12500, "age_ms": 100, "crowded": False, "over_budget": False}
            room = dict(on=on, asked=active, refused=active and not on, prepare_eye=False, map_mb=1700,
                        rebuild_mb=reserve, needs_mb=1700 + reserve, free_mb=3800, begun=int(on), ended_full=0)
            gaps = [dict(tick_ms=100, shown_gap_ms=130)]
            if active and age > .2:
                gaps.append(dict(tick_ms=round((began + .18) * 1000), shown_gap_ms=89))
            path = {"measured_input": {"left": 1432, "right": 1432, "height": 1616, "present_qpc": 2}}
            if single and issue != "legacy":
                right = scale == 100
                width, height = (1792, 2016) if right else (1432, 1616)
                qpc = row["pairs"] * 10
                observed = dict(eye="right" if right else "left", width=width, height=height, present_qpc=qpc)
                current = dict(native="one_eye", pose="same_epoch", delivery="fresh", outcome="stereo",
                               present_qpc=qpc, dlss_input_left=0 if right else width,
                               dlss_input_right=width if right else 0, dlss_input_height=height)
                if issue == "missing" and age >= 1.6:
                    observed = None
                if issue == "previous":
                    current["present_qpc"] += 1
                if issue == "reuse":
                    current["delivery"] = "reused"
                if issue == "wrong":
                    observed["eye"] = "left" if right else "right"
                if issue != "mixed":
                    path["measured_input"] = None
                path.update(measured_single=observed, latest=current)
            return row | dict(sample_tick_ms=round(game.time * 1000), views_sent=1 if single else 2, one_eye=single,
                              hitches=gaps, frames_repeated=int(active and age > .2),
                              pair_path=path,
                              eye_percent=80 if issue == "scale" and active else game.percent, render_scale_percent=80,
                              two_view_pairs=row["pairs"] - n, one_eye_single=n, one_eye_both=int(stopped),
                              one_eye_made=n + int(on), game_memory=memory, picture_whole=room,
                              own_middle=row["own_middle"] if on and issue != "small" else "made")

        game.stage.ask.side_effect = respond
        env = {"DS2VR_TRIAL_PART": "activation", "DS2VR_TRIAL_SCALE": str(scale)}
        meter = mock.Mock(read=lambda: {"used_mb": 15600 if issue == "full" else 11000})
        with mock.patch.dict(os.environ, env), mock.patch.object(gpu_meter, "meter", meter), \
                mock.patch.object(one_eye_trial, "CardTime", side_effect=AssertionError("activation does not walk")):
            try:
                one_eye_trial.run(game.stage)
            finally:
                self.assertEqual((game.form, game.percent, held), (4, 80, False))
                self.assertFalse(game.stage.stick.called or game.stage.press.called or game.stage.arrived.called)
                self.assertFalse(any(c.args[:1] == ("panel",) for c in game.stage.ask.call_args_list))
                if issue == "full": self.assertEqual(game.changes, 0)
        notes = next(c.kwargs for c in reversed(game.stage.note.call_args_list) if "activation" in c.kwargs)
        self.samples = notes["activation_samples"]
        return notes["activation"]

    def test_cold_budget_then_real_map_and_a_full_steady_second_at_both_sizes(self):
        for scale in (80, 100):
            row = self.observe(scale)
            self.assertEqual(row["scale"], scale)
            self.assertLess(row["admitted_ms"], row["first_map_ms"])
            self.assertGreaterEqual(row["first_map_ms"], 600)
            self.assertGreaterEqual(row["single"], 25)
            self.assertEqual(row["both"], 0)
            self.assertEqual([g["shown_gap_ms"] for g in row["before_hitches"]], [130])
            self.assertEqual([g["shown_gap_ms"] for g in row["active_hitches"]], [130, 89])
            self.assertEqual(row["repeat_delta"], 1)
            self.assertIn("observed_single", row)
            self.assertIsNone(row["observed_px"])
            measured = row["observed_single"]
            expected = ("left", 1432, 1616) if scale == 80 else ("right", 1792, 2016)
            self.assertEqual((measured["eye"], measured["width"], measured["height"]), expected)
            active = [s for s in self.samples if s["phase"] == "steady"]
            self.assertEqual(active[-1]["measured_single"], measured)
            self.assertGreater(measured["present_qpc"], active[0]["measured_single"]["present_qpc"])
            self.assertTrue(all(s["measured_single"] is None for s in self.samples if s["views_sent"] == 2))

    def test_only_a_current_single_input_is_evidence_of_its_size(self):
        legacy = self.observe(80, "legacy")
        self.assertEqual((legacy["repeat_delta"], legacy["observed_px"]["height"]), (1, 1616))
        self.assertIsNone(legacy["observed_single"])
        for issue in ("missing", "previous", "reuse", "wrong", "mixed"):
            with self.subTest(issue=issue):
                row = self.observe(100, issue)
                self.assertIsNone(row["observed_single"])
                self.assertGreaterEqual(row["single"], 25)
                if issue == "missing":
                    self.assertTrue(any(s["measured_single"] for s in self.samples if s["phase"] == "steady"))

    def test_no_false_success_or_persistent_selection(self):
        for issue in ("never", "drop", "scale", "small", "reserve", "full"):
            with self.subTest(issue=issue), self.assertRaises((stages.Unknown, stages.Failed)):
                self.observe(100, issue)


class Steady(unittest.TestCase):
    def measured(self, game, memory=13800, move=""):
        meter = mock.Mock(read=lambda: {"used_mb": memory})
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_PART": "steady", "DS2VR_TRIAL_MOVE":move}), mock.patch.object(gpu_meter, "meter", meter), \
                mock.patch.object(one_eye_share, "CardTime", lambda: mock.Mock(read=lambda: ({}, 0, 0))), \
                mock.patch.object(one_eye_trial, "CardTime", lambda: mock.Mock(read=lambda: ({}, 0, 0))):
            try: one_eye_trial.run(game.stage)
            finally:
                self.assertEqual((game.form, game.percent), (4, 80))
                self.assertFalse(game.stage.arrived.called)
        return {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}

    def test_equal_time_in_both_directions_and_no_old_hitches(self):
        notes = self.measured(Moving())
        self.assertEqual([row["form"] for row in notes["visits"]], ["sharp", "one_eye", "one_eye", "sharp"])
        for row in notes["pace"].values():
            self.assertAlmostEqual(row["seconds"], 30, delta=.5)
            self.assertEqual((row["hitches"], row["per_s"]), (0, 30))
        self.assertGreater(notes["walk"]["one_eye_single"], 100)

    def test_walk_is_measured_at_the_body_and_restored_by_the_owner(self):
        game = Moving()
        walk = self.measured(game)["walk"]
        self.assertGreater(walk["travel_m"], 5)
        self.assertGreater(len(walk["motion"]), 8)
        self.assertTrue(all(r["action"]==1 and not r["board"] for r in walk["motion"]))
        self.assertTrue(game.stage.context["restore_private_scene"])
        self.assertFalse(game.driving or game.tracking or game.stage.reload.called)

    def test_stick_camera_alone_fall_teleport_and_action_change_cannot_prove_a_walk(self):
        for issue in ("frozen", "vertical", "camera", "jump", "pose", "stale"):
            with self.subTest(issue=issue):
                game = Moving(issue=issue)
                with self.assertRaises(stages.Unknown): self.measured(game)
                self.assertFalse(game.driving or game.tracking)
                self.assertTrue(game.stage.context["restore_private_scene"])

    def test_parked_board_and_truck_never_count_as_driving(self):
        for scene, board in (("open-ground",True),("vehicle",False)):
            game = Moving(scene=scene)
            notes = self.measured(game)
            for row in notes["visits"]:
                self.assertEqual(row["travel_m"], 0)
                self.assertTrue(all(r["action"]==14 and r["board"]==board for r in row["motion"]))
            self.assertFalse(game.gas or game.driving or game.tracking)
            self.assertNotIn("ride", notes)

    def test_board_keeps_a_full_second_of_counts_after_the_short_pulse_starts(self):
        game = Moving(scene="open-ground", issue="boundary")
        ride = self.measured(game, move="board")["ride"]
        self.assertEqual(game.gas, [260])
        self.assertGreaterEqual(ride["seconds"], .97)
        self.assertGreaterEqual(ride["pairs"], 24)
        self.assertEqual(ride["pairs"] - ride["one_eye_single"], 1)
        points = ride["motion"]
        for key in ("pairs", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped"):
            self.assertEqual(points[-1][key] - points[0][key], ride[key])
        self.assertTrue(any(p["rt"] and p["one_eye_made"] > points[0]["one_eye_made"] for p in points))
        self.assertTrue(all(p["one_eye_both"] == points[0]["one_eye_both"] for p in points))

    def test_board_requires_the_same_visit_real_motion_and_a_short_bounded_pulse(self):
        game = Moving(scene="open-ground")
        notes = self.measured(game, move="board")
        ride = notes["ride"]
        self.assertNotIn("pace", notes)
        self.assertTrue(ride["travel_m"] >= .25 and ride["pairs"] > 5 and ride["one_eye_both"] == 0)
        self.assertEqual(len(game.gas),1)
        self.assertTrue(0 < game.gas[0] <= 300)
        self.assertTrue(game.stage.context["restore_private_scene"])
        self.assertFalse(game.driving or game.tracking)
        for issue in ("frozen", "vertical", "camera", "jump", "remount", "pose", "stale", "no_pad", "wrong_start"):
            with self.subTest(issue=issue):
                game = Moving(scene="open-ground",issue=issue)
                with self.assertRaises(stages.Unknown): self.measured(game, move="board")
                if issue=="wrong_start": self.assertFalse(game.gas)
                self.assertTrue(game.stage.context["restore_private_scene"])
                self.assertFalse(game.tracking)

    def test_unsupported_scene_nonprivate_game_or_simulator_mismatch_never_moves(self):
        for why in ("scene","reload","pid","runtime","hash","folder"):
            with self.subTest(why=why):
                game = Moving(scene="slope-2" if why=="scene" else "open-ground")
                if why=="reload": game.stage.reload = None
                if why=="pid": game.stage.pid = 3
                if why=="runtime": game.stage.first["runtime"]="headset"
                if why=="hash": game.stage.context["scene_sha256"] = "1"*64
                if why=="folder": game.stage.folder = game.stage.sim_folder.parent / "unrelated"
                with self.assertRaises(stages.Broken): self.measured(game, move="board")
                self.assertFalse(game.gas or game.driving or game.tracking)
                if why!="reload": self.assertFalse(game.stage.reload.called)
        game = Moving()
        game.stage.reload = None
        with self.assertRaises(stages.Broken): self.measured(game)
        self.assertFalse(game.driving)

    def test_movement_interruption_leaves_no_input_or_partial_pass(self):
        for scene, move in (("slope-2",""),("open-ground","board")):
            game = Moving(scene=scene, issue="pipe")
            with self.assertRaisesRegex(stages.Broken,"read interrupted"): self.measured(game, move=move)
            self.assertTrue(game.stage.context["restore_private_scene"])
            self.assertFalse(game.driving or game.tracking)
            self.assertTrue(game.stage.neutral.called)

    def test_switches_or_real_hitches_fail(self):
        with self.assertRaisesRegex(stages.Failed, "both eyes"): self.measured(Moving(changes=True))
        with self.assertRaisesRegex(stages.Failed, "hitches"): self.measured(Moving(hitches=2))

    def test_reset_and_late_pulse_are_located_in_the_visit(self):
        row = self.measured(Moving(hitches=.02))["visits"][2]
        self.assertGreater(row["hitches"], 0)
        self.assertEqual(sum(event["hitches"] for event in row["events"]), row["hitches"])
        self.assertEqual(sum(event["anew"] for event in row["events"]), row["one_eye_larger_anew"])
        self.assertTrue(all(0 <= a < b < 15.1 for a, b in (event["seconds"] for event in row["events"])))

    def test_bad_timing_or_a_full_card_cannot_pass(self):
        with self.assertRaisesRegex(stages.Unknown, "90 Hz"): self.measured(Moving(period=8_333_333))
        with self.assertRaisesRegex(stages.Unknown, "15600 MB"): self.measured(Moving(), 15600)

    def test_only_one_eye_moves_up(self):
        game = Moving()
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_SCALE": "100"}):
            rows = self.measured(game)["visits"]
            self.assertEqual([row["percent"] for row in rows], [[80, 80], [100, 100], [100, 100], [80, 80]])
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_SCALE": "78"}):
            with self.assertRaisesRegex(stages.Unknown, "80"): self.measured(Moving())

    def test_detail_returns_in_reverse_order_and_rejects_fallback(self):
        env = {"DS2VR_TRIAL_PART": "detail", "DS2VR_TRIAL_FORMS": "4@80,2@80,2@100"}
        with mock.patch.dict(os.environ, env), mock.patch.object(gpu_meter, "meter") as meter, \
                mock.patch.object(one_eye_share, "CardTime", lambda: mock.Mock(read=lambda: ({}, 0, 0))):
            meter.read.return_value = {"used_mb": 14000}
            game = FormsPlayer()
            picture_sharp.run(game.stage)
            visits = game.stage.note.call_args.kwargs["visits"]
            self.assertEqual(list(visits), ["form4at80_1", "form2at80_1", "form2at100_1", "form2at100_2", "form2at80_2", "form4at80_2"])
            self.assertEqual(visits["form2at80_1"]["card_mb"], 14000)
            with self.assertRaisesRegex(stages.Unknown, "One eye"): picture_sharp.run(FormsPlayer(stuck=True).stage)
            meter.read.return_value = {"used_mb": 15600}
            with self.assertRaisesRegex(stages.Unknown, "15600 MB"): picture_sharp.run(FormsPlayer().stage)


if __name__ == "__main__":
    unittest.main()
