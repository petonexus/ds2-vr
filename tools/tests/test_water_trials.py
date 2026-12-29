import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_placement import PlacementPlayer, WaterPlayer
import stage as stages
import trial


class WaterTrials(unittest.TestCase):
    def test_water_pair_reverts_both_lenses_and_custom_separation_after_a_lost_capture(self):
        from water_trial import compare_views
        for lost in (True, False, "lenses"):
            player = PlacementPlayer.for_trial("toolscqpfield")
            separation = 66
            player.stage.baseline = {"eyes.separation": 66}
            frames = []
            def read(*words):
                nonlocal separation
                if words[:2] == ("set", "eyes.separation"):
                    separation = int(words[2])
                if words == ("vr", "status"):
                    return dict(state="eyes", separation_mm=separation, pairs=int(45*player.time))
                return dict(ok=True)

            def capture(name, **kwargs):
                frames.append((name, separation))
                if lost is True and name == "water-symmetric":
                    raise stages.Failed("lost")
                edges = (-49, 49) if name == "water-symmetric" and not lost else (-54, 44)
                view = {"fovDeg": dict(l=edges[0], r=edges[1], u=55, d=-55)}
                return {"views": [view, view], "submittedProjectionViews": [{}, {}]}

            player.stage.ask.side_effect = read
            player.stage.picture.side_effect = capture
            if lost:
                with self.assertRaisesRegex(stages.Unknown if lost == "lenses" else stages.Failed, lost if lost == "lenses" else "lost"):
                    compare_views(player.stage)
            else:
                compare_views(player.stage)
                self.assertEqual(frames, [("water-first", 66), ("water-repeat", 66), ("water-zero", 0),
                                          ("water-symmetric", 0), ("water-return", 66)])
            self.assertEqual(separation, 66)
            player.stage.sim.assert_any_call("fov profile")

    def test_shore_wade_releases_the_run_click_and_stick_on_dropping_breath(self):
        from water_trial import walk_in
        player = WaterPlayer()
        player.where[1] = 125

        def observe(*words):
            reply = player.answer(*words)
            if words == ("vitals",):
                reply["percent"]["breath"] = 55 if player.running else 100
            return reply

        player.stage.ask.side_effect = observe
        rows = walk_in(player.stage, 64)
        self.assertEqual(rows[-1].get("breath"), 55)
        self.assertFalse(player.running)
        self.assertEqual(player.held[0], (0, 0))
        player.stage.sim.assert_any_call("click l up")

    def test_field_rotation_compares_three_post_turn_pairs_before_restoring_optics(self):
        p = WaterPlayer()
        trial.load("fieldview")(p.stage)
        frames = [c.args[0] for c in p.stage.picture.call_args_list]
        self.assertEqual(frames[-5:], ["field-moving", "field-rest", "field-settled", "field-late", "field-return"])
        self.assertEqual(p.scale, 1)

    def test_field_rotation_rejects_a_nonzero_baseline_and_restores_the_previous_one(self):
        p = WaterPlayer()
        p.stage.baseline = {"eyes.separation": .9}
        def lost(*args):
            reply = p.answer(*args)
            if args == ("vr", "status"):
                reply["separation_mm"] = 55
            return reply

        p.stage.ask.side_effect = lost
        with self.assertRaisesRegex(stages.Unknown, "separation"):
            trial.load("fieldview")(p.stage)
        self.assertEqual(p.scale, .9)
        p.stage.sim.assert_any_call("fov profile")
        self.assertTrue(p.stage.context.get("restore_private_scene"))

    def test_field_views_need_the_equal_lenses_in_the_pictures_themselves(self):
        p = WaterPlayer()
        p.keeps_lenses = True
        with self.assertRaisesRegex(stages.Unknown, "equal lenses"):
            trial.load("fieldview")(p.stage)
        p.stage.sim.assert_any_call("fov profile")

    def test_field_turn_needs_a_head_that_is_turning_when_the_picture_is_taken(self):
        p = WaterPlayer()
        p.orbits = False
        with self.assertRaisesRegex(stages.Unknown, "not turning"):
            trial.load("fieldview")(p.stage)

    def test_a_slow_turn_with_a_black_edge_fails_after_every_picture_is_kept(self):
        # S021/026: drawn 0.501 degrees earlier, with nothing past the edge. 18 of 2064 columns stayed black.
        p = WaterPlayer()
        p.lag, p.margin = .501, 0
        with self.assertRaisesRegex(stages.Failed, "past both edges"):
            trial.load("fieldview")(p.stage)
        self.assertEqual(p.stage.picture.call_args.args, ("field-return",))
        self.assertEqual(p.scale, 1)

    def test_horizontal_turn_margin_cannot_hide_uncovered_top_or_bottom_corners(self):
        p = WaterPlayer()
        p.vertical_margin = 0
        with self.assertRaisesRegex(stages.Failed, "past both edges"):
            trial.load("fieldview")(p.stage)

    def test_wading_with_full_stamina_still_detects_native_breath_effort(self):
        player = WaterPlayer()

        def observe(*words):
            reply = player.answer(*words)
            if words == ("vitals",):
                values = reply["percent"]
                values["breath"], values["stamina"] = values["stamina"], 100
            return reply

        player.stage.ask.side_effect = observe
        trial.load("shoreline")(player.stage)
        self.assertFalse(player.running)

    def test_shoreline_needs_water_depletion_a_new_cue_and_both_controllers(self):
        for missing in ("", "water", "fall", "cue", "hand", "copy"):
            with self.subTest(missing=missing):
                p = PlacementPlayer.for_trial("toolscqpfield")
                if missing == "copy":
                    p.stage.context.clear()

                def wet():
                    return min(10, max(0, round(p.where[1] - 124)))

                def answer(*words, **kwargs):
                    if words == ("vitals",):
                        state = "water" if wet() and missing != "water" else "normal"
                        return dict(ok=True, percent=dict(stamina_state=state, stamina=98 - (0 if missing == "fall" else wet())))
                    sample = p.answer(*words, **kwargs)
                    if words == ("vr", "status"):
                        sample["water_cues"] = 21 + (0 if missing == "cue" else max(0, wet() - 2))
                    return sample

                def haptics():
                    return {"haptic" + s: dict(applied=8 + (0 if s == "L" and missing == "hand" else wet())) for s in "LR"}

                p.stage.state = haptics
                p.stage.ask.side_effect = answer
                if missing:
                    with self.assertRaises(stages.Unknown if missing in ("water", "fall", "copy") else stages.Failed):
                        trial.load("shoreline")(p.stage)
                else:
                    trial.load("shoreline")(p.stage)
                    p.stage.picture.assert_any_call("water-near", full=True)
                    self.assertTrue(p.stage.context["restore_private_scene"])
                self.assertEqual(p.held[0], (0, 0))
                self.assertFalse(p.forwarded)

    def test_back_to_shore_requires_dry_ground_and_a_quiet_water_channel(self):
        for issue in ("", "no_shore", "late_cue"):
            with self.subTest(issue=issue):
                player = WaterPlayer()
                wet = dry = 0
                def reply(*words):
                    nonlocal wet, dry
                    d = player.answer(*words)
                    if words == ("vitals",):
                        levels = d["percent"]
                        if levels["stamina_state"] == "water":
                            wet += 1
                        elif wet:
                            dry += 1
                            if issue == "no_shore":
                                levels["stamina_state"] = "water"
                    if words == ("vr", "status") and issue == "late_cue":
                        d["water_cues"] += dry
                    return d
                player.stage.ask.side_effect = reply
                if issue:
                    with self.assertRaises(stages.Unknown if issue == "no_shore" else stages.Failed):
                        trial.load("waterreturn")(player.stage)
                else:
                    trial.load("waterreturn")(player.stage)
                    self.assertGreater(dry, 2)
                    approach = next(c.kwargs["water_walk"] for c in player.stage.note.call_args_list if "water_walk" in c.kwargs)
                    self.assertLessEqual(sum(row["condition"] == "water" for row in approach), 18)
                self.assertEqual(player.held[0], (0, 0))
