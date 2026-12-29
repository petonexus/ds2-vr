"""A pair of repeated visits can distinguish a gain in texture from an exposure change or an unrelated picture."""
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]


def sample(seed, strength=1, light=1):
    rng = np.random.default_rng(seed)
    broad = rng.normal(0, 12, (18, 18)).repeat(8, 0).repeat(8, 1)
    fine = rng.normal(0, 5, broad.shape)
    return ((110 + broad + fine * strength) * light).astype(np.float32)


class Detail(unittest.TestCase):
    def test_floor_tiles_are_picked_for_each_eye_and_all_refreshes_must_agree(self):
        from eye_detail import floor_tiles, floor_result, describe
        left = floor_tiles("3,8,6,11")
        self.assertEqual(len(left), 16)
        self.assertNotIn((7, 9), left)
        for wrong in ("0,8,6,11", "4,4,8,12", "7,9,4,12", "7,9,9,10"):
            with self.assertRaises(ValueError): floor_tiles(wrong)
        gauges = {(kind, turn): [{k: describe(sample(4, 2 if kind == "b" else 1)) for k in left} for _ in range(3)]
                  for kind in "ab" for turn in ("1", "2")}
        a = floor_result(gauges, "a", "b", left)
        self.assertEqual((a["outcome"], a["patches"]), ("sharper", 16))
        gauges["b", "2"][2] = {k: describe(sample(4, 2, .5)) for k in left}
        dark = floor_result(gauges, "a", "b", left)
        self.assertEqual((dark["outcome"], dark["rejected"]["light"]), ("unknown", 16))

    def floor_pose(self):
        # The simulator's actual two views and pose in S135 #003, first reference frame.
        from eye_detail import geometry
        views = [{"eye": name, "pos": [sign * .0315, 1.7, 0], "fovDeg": dict(l=l, r=r, u=44., d=-55.)}
                 for name, sign, l, r in (("left", -1, -54., 40.), ("right", 1, -40., 54.))]
        drawn = [{"position": view["pos"], "orientation": [-.21643962, 0, 0, .976296008],
                  "fovRadians": [l, r, .839853466, -1.00588763]}
                 for view, (l, r) in zip(views, ((-1.09279978, .948163927), (-.948163927, 1.09279978)))]
        record = dict(head=dict(pos=[0, 1.7, 0], quat=[-.21644, 0, 0, .9763], ypr=[0, -25, 0]),
                      views=views, submittedProjectionViews=drawn, capturePoint="post_compositor",
                      layerCount=2, layers=[dict(type="quad", layerFlags=0), dict(type="projection", layerFlags=2)])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "form3at80_1_f001530.json"
            path.write_text(json.dumps(record), encoding="utf-8")
            return geometry(path.with_name(path.stem + "_left.png"))

    def test_floor_rejects_a_different_pose_or_a_layer_over_the_scene(self):
        from eye_detail import check_floor_geometry
        good = self.floor_pose()
        check_floor_geometry([good, good], -25)
        for changed in (good[:-1] + (False,), ({"ypr": [0, 0, 0]},) + good[1:], good[:2] + (None,) + good[3:],
                        good[:4] + ("projection", True)):
            with self.assertRaises(ValueError): check_floor_geometry([good, changed], -25)

    def test_horizon_requires_every_corner_in_each_eye_below_the_skyline(self):
        from eye_detail import floor_tiles, horizon_tiles
        pose = self.floor_pose()
        for side, area in (("left", "11,4,15,4/7,5,15,5/10,6,11,6"), ("right", "7,4,11,4/3,5,11,5/5,6,6,6")):
            with self.assertRaises(ValueError): floor_tiles(area)
            self.assertEqual(len(horizon_tiles(area, pose, side)), 16)
            with self.assertRaises(ValueError): horizon_tiles("1,3,15,3", pose, side)
        # The row 4 centres remain below the horizon, but the upper corners rise above it at a wider lens.
        pose[1][1]["fovDeg"]["u"] = 46
        with self.assertRaises(ValueError): horizon_tiles("1,4,15,4", pose, "right")

    def test_photo_visit_keeps_rate_but_cannot_pass_or_fail_a_pace_test(self):
        import gpu_meter
        import one_eye_share
        import picture_sharp
        import stage as stages
        from fake_one_eye import FormsPlayer
        real = picture_sharp.weighed
        def slow(*args):
            seen, cost = real(*args)
            return [s | {"sharpness_percent": 0} for s in seen], cost | {"per_s": 23.2}
        env = {"DS2VR_TRIAL_PART": "floor", "DS2VR_TRIAL_PITCH": "-25", "DS2VR_TRIAL_ALIVE": "0", "DS2VR_TRIAL_FORMS": "3@80,2@80"}
        with mock.patch.dict(os.environ, env), mock.patch.object(gpu_meter, "meter") as meter, \
                mock.patch.object(one_eye_share, "CardTime", lambda: mock.Mock(read=lambda: ({}, 0, 0))), \
                mock.patch.object(picture_sharp, "weighed", slow):
            meter.read.return_value = {"used_mb": 14000}
            game = FormsPlayer()
            picture_sharp.run(game.stage)
            notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
            self.assertEqual(notes["floor_photo"], {"pitch": -25, "rate_judged": False})
            self.assertEqual(list(notes["visits"]), ["form3at80_1", "form2at80_1", "form2at80_2", "form3at80_2"])
            self.assertEqual(notes["visits"]["form3at80_1"]["per_s"], 23.2)
            game.stage.head.assert_any_call(0, -25)
            with mock.patch.dict(os.environ, {"DS2VR_TRIAL_PART": "detail", "DS2VR_TRIAL_PITCH": ""}):
                with self.assertRaisesRegex(stages.Failed, "30 pairs"): picture_sharp.run(FormsPlayer().stage)
            for bad in ({"DS2VR_TRIAL_ALIVE": "1"}, {"DS2VR_TRIAL_PITCH": "1"}, {"DS2VR_TRIAL_FORMS": "3@80,2@auto"}):
                with mock.patch.dict(os.environ, bad), self.assertRaises(stages.Unknown): picture_sharp.run(FormsPlayer().stage)

    def test_rejection_counts_motion_separately_from_light(self):
        from eye_detail import describe, rejected, offset
        plain = sample(4)
        a = describe(plain)
        self.assertEqual(rejected(a, a), "match")
        self.assertEqual(rejected(a, None), "blank")
        self.assertEqual(rejected(a, describe(sample(4, light=.65))), "light")
        self.assertEqual(rejected(a, describe(sample(5))), "moved")
        self.assertEqual(offset(plain, np.roll(plain, (5, -7), axis=(0, 1))), [-7, 5])

    def test_compares_only_the_same_subject_in_similar_light(self):
        from eye_detail import compare
        a = sample(3)
        self.assertAlmostEqual(compare(a, sample(3, light=1.05)), 0, delta=.005)
        self.assertGreater(compare(a, sample(3, 2)), .15)
        self.assertLess(compare(a, sample(3, .35)), -.05)
        self.assertIsNone(compare(a, sample(3, light=.6)))
        self.assertIsNone(compare(a, sample(5)))
        self.assertIsNone(compare(a, np.full_like(a, 110)))

    def test_a_gain_has_to_outweigh_the_difference_between_visits(self):
        from eye_detail import report
        self.assertEqual(report([(.08, .09)] * 11)["outcome"], "unknown")
        self.assertEqual(report([(.08, .09)] * 12)["outcome"], "sharper")
        self.assertEqual(report([(.0, .05)] * 12)["outcome"], "unclear")
        self.assertEqual(report([(-.07, -.09)] * 12)["outcome"], "softer")


if __name__ == "__main__":
    unittest.main()
