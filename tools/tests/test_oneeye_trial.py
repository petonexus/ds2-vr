"""lab/trials/oneeye.py over a stand-in game: both ways are measured, and a pair that did not come whole fails it."""
import math
import os
import runpy
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import beside_cost
import one_eye_change
import one_eye_glitches
import one_eye_opening
import one_eye_pops
import one_eye_share
import one_eye_trial
import stage as stages
import picture_forms
import picture_sharp
import picture_whole
import whole_cost
from fake_one_eye import BesidePlayer, ChangePlayer, FormsPlayer, FullCardPlayer, GlitchPlayer, OneEyePlayer, OneEyeSharePlayer, OpeningPlayer, StripPlayer, WeighedPlayer

ANSWER = FormsPlayer.answer


class Meter:
    def read(self):
        return {}, 0, 0


class Trial(unittest.TestCase):
    def run_trial(self, game, **how):
        with mock.patch.object(one_eye_trial, "CardTime", Meter):
            one_eye_trial.run(game.stage, **how)
        return game.stage

    def test_both_ways_are_measured_there_and_back(self):
        stage = self.run_trial(OneEyePlayer())
        rows = stage.note.call_args.kwargs["rows"]
        self.assertEqual([name for name in rows if name.startswith("still")], ["still pair 0", "still one 1", "still one 2", "still pair 3"])
        self.assertEqual(rows["still pair 0"]["one_eye_single"], 0)
        self.assertGreater(rows["still one 1"]["one_eye_single"], 100)
        self.assertEqual(len(list(Path(stage.folder).glob("hands_one_f*_left.png"))), 8)

    def test_the_walk_alone_keeps_a_burst_of_each_way(self):
        stage = self.run_trial(OneEyePlayer(), walks=True)
        self.assertEqual(list(stage.note.call_args.kwargs["rows"]), ["walk pair", "walk one", "walk his"])
        self.assertEqual([len(list(Path(stage.folder).glob(f"walk_{way}_f*_left.png"))) for way in ("pair", "one", "start", "his")], [8, 8, 8, 8])

    def test_a_selected_form_must_send_a_single_view_before_the_walk(self):
        class Starting(OneEyePlayer):
            ready = True
            first = True

            def answer(self, *words, **kwargs):
                row = super().answer(*words, **kwargs)
                if words == ("vr", "status"):
                    drawn = self.ready and not self.first
                    row.update(picture_form="one_eye", views_sent=1 if drawn else 2, one_eye=drawn,
                               one_eye_single=row["one_eye_single"] + int(drawn))
                    self.first = False
                return row

        stage = self.run_trial(Starting(), walks=True)
        self.assertEqual(len(list(Path(stage.folder).glob("walk_one_f*_left.png"))), 8)
        stuck = Starting()
        stuck.ready = False
        with self.assertRaisesRegex(stages.Failed, "single view"):
            self.run_trial(stuck, walks=True)

    def test_an_old_comparison_restores_the_new_one_eye_setting(self):
        for game in (OneEyePlayer(), OneEyeSharePlayer()):
            game.STARTS = dict(game.STARTS, **{"own.single": 2})
            with mock.patch.object(one_eye_share, "CardTime", Meter):
                if isinstance(game, OneEyeSharePlayer): one_eye_share.run(game.stage)
                else: self.run_trial(game, walks=True)
            picks = [call.args[2] for call in game.stage.ask.call_args_list if call.args[:2] == ("set", "own.single")]
            self.assertIn("1", picks)
            self.assertEqual(picks[-1], "2")

    def test_an_opening_without_the_option_only_walks(self):
        stage = self.run_trial(OneEyePlayer(chosen=False), walks=True)
        self.assertEqual([len(list(Path(stage.folder).glob(f"walk_off{walk}_f*_left.png"))) for walk in (1, 2, 3, 4)], [8] * 4)
        sticks = [call.args for call in stage.stick.call_args_list]
        self.assertEqual(sticks.count((0, 1)), 4, "each burst has a walk of its own: writing eight pictures takes ten seconds")

    def test_that_walk_can_be_taken_with_another_build(self):
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_DLL": "main.dll"}), mock.patch.object(one_eye_trial.Versus, "load") as load, \
                mock.patch.object(one_eye_trial.Versus, "warm") as warm:
            self.run_trial(OneEyePlayer(chosen=False), walks=True)
        load.assert_called_once_with("main.dll"), warm.assert_called_once_with()

    def test_a_walk_without_made_pictures_says_nothing(self):
        game = OneEyePlayer(chosen=False)
        game.makes = False
        with self.assertRaisesRegex(stages.Failed, "pictures were made"):
            self.run_trial(game, walks=True)

    def test_pairs_that_were_skipped_fail_it(self):
        with self.assertRaisesRegex(stages.Failed, "every pair came whole"):
            self.run_trial(OneEyePlayer(whole=.5))

    def test_a_share_that_goes_up_passes_and_one_that_stays_fails(self):
        with mock.patch.object(one_eye_share, "CardTime", Meter):
            game = OneEyeSharePlayer()
            one_eye_share.run(game.stage)
            rows = game.stage.note.call_args.kwargs["rows"]
            self.assertEqual((rows["at80"]["percent"][-1], rows["found"]["percent"][-1]), (80, 100))
            with self.assertRaisesRegex(stages.Failed, "drawn larger"):
                one_eye_share.run(OneEyeSharePlayer(stuck=True).stage)

    def test_the_forms_change_and_one_that_stays_or_keeps_memory_fails(self):
        game = FormsPlayer()
        picture_forms.run(game.stage)
        notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual([len(notes["changes"]), list(notes["visits"])], [20, ["today_0", "one_eye_1", "today_1", "one_eye_2", "today_2"]])
        self.assertEqual(game.form, 4, "the game is left in the form that it opened in")
        with self.assertRaisesRegex(stages.Failed, "in the form today"):
            picture_forms.run(FormsPlayer(stuck=True).stage)
        with self.assertRaisesRegex(stages.Failed, "memory comes back"):
            picture_forms.run(FormsPlayer(keeps=20).stage)

    def test_the_picture_of_today_is_kept_beside_that_of_another_build(self):
        game = FormsPlayer()
        game.stage.dll = Path("mine.dll")
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_DLL": "main.dll"}), mock.patch.object(picture_forms.Versus, "load") as load, \
                mock.patch.object(picture_forms.Versus, "warm"):
            picture_forms.as_before(game.stage)
        self.assertEqual([call.args[0] for call in load.call_args_list], ["main.dll", "mine.dll", "main.dll"])
        self.assertEqual([len(list(Path(game.stage.folder).glob(f"{name}_f*_left.png"))) for name in ("new_0", "old_1", "new_2", "old_3")], [6] * 4)

    def test_the_strip_is_used_by_hand_and_one_that_does_not_hear_the_stick_fails(self):
        game = StripPlayer()
        picture_forms.by_hand(game.stage)
        self.assertEqual([game.form, game.panel.open, game.panel.fit["render_scale_percent"]], [4, False, 60])
        with self.assertRaisesRegex(stages.Failed, "the stick to the right goes to the larger eyes"):
            picture_forms.by_hand(StripPlayer(deaf=True).stage)
        with self.assertRaisesRegex(stages.Failed, "a click on the render scale takes a step and leaves the strip"):
            picture_forms.by_hand(StripPlayer(wide=True).stage)

    def test_each_picture_named_is_kept_twice_and_one_of_another_size_fails(self):
        self.assertEqual(picture_sharp.asked("4@80,2@100+own.steps=0,2@auto"), [("form4at80", "4", "80", {}), ("form2at100-steps0", "2", "100", {"own.steps": "0"}), ("form2atauto", "2", "auto", {})])
        with self.assertRaisesRegex(ValueError, "form@percent"): picture_sharp.asked("4,3")
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_FORMS": "0@80,2@80"}):
            game = FormsPlayer()
            picture_sharp.run(game.stage)
            self.assertEqual([len(list(game.stage.folder.glob(f"form{form}at80_{turn}_f*_left.png"))) for turn in (1, 2) for form in (0, 2)], [3] * 4)
            with mock.patch.dict("os.environ", {"DS2VR_TRIAL_ALIVE": "1"}):
                picture_sharp.run((game := FormsPlayer()).stage)
                self.assertEqual(len(list(game.stage.folder.glob("form2at80_*_f*_left.png"))), 6, "and with a head that never rests")
            game = FormsPlayer()
            game.fixed = 70
            with self.assertRaisesRegex(stages.Failed, "is drawn at 80 %"): picture_sharp.run(game.stage)

    def test_a_switch_of_one_picture_is_back_for_the_next_and_at_the_end(self):
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_FORMS": "2@80+own.steps=0,2@80,4@80"}):
            picture_sharp.run((game := GlitchPlayer()).stage)
            self.assertEqual([value for key, value in (one for one in game.told if len(one) == 2) if key == "own.steps"], ["0", "1", "1"] * 2 + ["1"])
            self.assertEqual(len(list(game.stage.folder.glob("form2at80-steps0_*_f*_left.png"))), 6)

    def test_an_eye_asked_to_be_wider_has_to_be(self):
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_FORMS": "2@80", "DS2VR_TRIAL_SET": "own.field=1,own.across=1.25"}):
            picture_sharp.run((game := FormsPlayer()).stage)
            notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
            self.assertEqual((notes["visits"]["form2at80_1"]["one_eye_wide"], game.wide), (2240, 1.25))
            game = FormsPlayer()
            game.narrow = True
            with self.assertRaisesRegex(stages.Failed, "wider than its tile"): picture_sharp.run(game.stage)
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_FORMS": "4@80,2@auto+own.across=1,2@auto+own.across=0"}):
            picture_sharp.run((game := GlitchPlayer()).stage)
            self.assertEqual(float([one[1] for one in game.told if one[0] == "own.across"][-1]), GlitchPlayer.STARTS["own.across"])
            (game := GlitchPlayer()).narrow = True
            with self.assertRaisesRegex(stages.Unknown, "says nothing of own.across"): picture_sharp.run(game.stage)

    def test_an_opening_with_one_eye_goes_through_its_loads_and_a_full_card_or_one_that_is_not_given_back_fails(self):
        def play(**others):
            game = OpeningPlayer(**others)
            with game.patch: one_eye_opening.run(game.stage)
            return game
        game = play()
        self.assertEqual((game.loads, game.form, game.others), (3, int(picture_forms.FIRST), 0), "and leaves the game with the picture that it starts with")
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_SET": "own.across=1", "DS2VR_TRIAL_WAY": "field-04"}): self.assertEqual(play().wide, 1, "with a wider eye too")
        with self.assertRaisesRegex(stages.Failed, "600 are asked for"): play(load=500)
        with self.assertRaisesRegex(stages.Failed, "today's picture on a card that others keep busy"): play(stays=True)

    def test_what_stands_in_one_pair_alone_is_found_and_what_goes_on_is_not(self):
        grain = np.random.default_rng(1).random((120, 240)) * 40 + 100
        moving = lambda i: np.roll(grain, i, 1)  # a pixel a refresh, as in a slow look
        self.assertEqual(max(one[0] for one in one_eye_pops.blinks([moving(i) for i in range(12)])), 0)
        for lasts in (1, 3):
            pictures = [moving(i) for i in range(12)]
            for i in range(5, 5 + lasts): pictures[i][24:72, 130:] -= 40  # far mountains without their light, right of a straight line
            found = one_eye_pops.blinks(pictures)
            self.assertEqual([one[0] > one_eye_pops.FEW for one in found], [5 <= i < 5 + lasts for i in range(12)], lasts)
        stays = [moving(i) - 40 * (i > 5) for i in range(12)]
        self.assertEqual(max(one[0] for one in one_eye_pops.blinks(stays)), 0, "a change that stays is none")
        self.assertEqual(one_eye_pops.ways("step=0;step=1,field=1"), [("step0", {"own.step": "0"}), ("step1-field1", {"own.step": "1", "own.field": "1"})])

    def test_the_change_of_the_kind_is_looked_at_and_a_hand_that_is_not_seen_fails(self):
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_YAWS": "0", "DS2VR_TRIAL_WAYS": "step=0;step=1"}):
            one_eye_pops.run((game := ChangePlayer()).stage)
            self.assertEqual(game.form, int(picture_forms.FIRST))
            with mock.patch.dict("os.environ", {"DS2VR_TRIAL_WAYS": "step=1;step=1,field=1,across=1.25"}): one_eye_pops.run((game := ChangePlayer()).stage)
            self.assertEqual(game.wide, 0, "what one way sets the others and the end do not have")
            with self.assertRaisesRegex(stages.Failed, "the kinds did change"): one_eye_pops.run(ChangePlayer(deaf=True).stage)

    def test_what_one_eye_did_wrong_is_kept_for_each_way_and_every_number_is_as_it_began(self):
        rows = {"far": {f"{way}_y{yaw}" for way in ("step1", "step2", "single0") for yaw in (0, 90)}, "sway": {f"{way}_y{yaw}{turn}" for way in ("step1", "single0") for yaw in (0, 90) for turn in "ab"}, "rim": {f"{way}_y{yaw}" for way in ("single1", "single0", "single1-field1") for yaw in (0, 120, 240)},
                "rain": {"single2-rain0", "single2-rain2"}, "glow": {f"{way}_{then}" for way in ("glow0", "glow1") for then in ("one", "both", "turn")},
                "strokes": {f"{way}_y{yaw}v{speed}" for way in ("single1", "single0", "single1-field0", "single0-form0") for yaw in (0, 90) for speed in (60, 140)},
                "aside": {f"{way}_y{yaw}" for way in ("fill0", "fill1", "single0") for yaw in (0, 90)}, "minute": {"single1-room1-empty1", "single1-room0-empty0", "single0"}, "rest": {"single0", "single1-room0-empty0", "single1-room1-empty1"},
                "near": {f"{way}_y{yaw}" for way in ("single1-near1", "single1-near0", "single0") for yaw in (0, 120, 240)}}
        for part, names in rows.items():
            with self.subTest(part), mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": part, "DS2VR_TRIAL_YAWS": "0,90"}):
                game = GlitchPlayer()
                with mock.patch.multiple(one_eye_glitches, suns=game.suns, shapes=game.shapes): runpy.run_path(str(ROOT / "lab/trials/oneeyeglitches.py"))["trial"](game.stage)
                notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
                self.assertEqual((set(notes["rows"]), game.form), (names, int(picture_forms.FIRST)))
                last = {key: float(value) for key, value in (one for one in game.told if len(one) == 2 and one[0].startswith("own."))}
                self.assertEqual(last, {key: GlitchPlayer.STARTS[key] for key in last})
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "sway", "DS2VR_TRIAL_YAWS": "0", "DS2VR_TRIAL_WAYS": "single=2"}): one_eye_glitches.run((game := GlitchPlayer()).stage)
        kinds = "".join(one[1] for one in game.told if one[0] == "own.single")
        self.assertRegex(kinds, "20202", "on a vehicle the kind changes by hand as his head goes to and fro")
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "snow"}), self.assertRaisesRegex(stages.Unknown, "no part snow"): one_eye_glitches.run(GlitchPlayer().stage)

    def test_a_sun_that_gets_small_with_one_eye_is_seen(self):
        sky = Image.new("RGB", (400, 400), (90, 140, 180))
        (one := sky.copy()).paste((250, 250, 250), (100, 60, 110, 70)), (cloud := one.copy()).paste((250, 250, 250), (200, 60, 300, 160))
        self.assertEqual(one_eye_glitches.suns([one, cloud, sky]), [100, 100, 0], "a white cloud is no sun")
        for said, kind, changes in ((stages.Failed, "stays as large", {"dims": {"0", "1"}}), (stages.Unknown, "did not act", {"acts": False}), (stages.Unknown, "not in view", {"suns": lambda _, pictures: [0 for _ in pictures]})):  # (nowhere he looks)
            with self.subTest(kind), mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "glow"}), mock.patch.multiple(GlitchPlayer, **changes), self.assertRaisesRegex(said, kind):
                game = GlitchPlayer()
                with mock.patch.multiple(one_eye_glitches, suns=game.suns, shapes=game.shapes): one_eye_glitches.run(game.stage)

    def test_a_sun_that_gets_narrow_with_a_wide_eye_is_seen(self):
        sky = Image.new("RGB", (400, 400), (90, 140, 180))
        (round_ := sky.copy()).paste((250, 250, 250), (100, 60, 110, 70)), (narrow := sky.copy()).paste((250, 250, 250), (100, 60, 108, 72))
        self.assertEqual([round(one, 1) for one in one_eye_glitches.shapes([round_, narrow, sky])], [1, .7, 0])
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "glow", "DS2VR_TRIAL_WAYS": "glow=1,across=1;glow=1,across=0"}):
            def play(ovals=GlitchPlayer.ovals, narrow=False):
                with mock.patch.object(GlitchPlayer, "ovals", ovals):
                    (game := GlitchPlayer()).narrow = narrow
                    with mock.patch.multiple(one_eye_glitches, suns=game.suns, shapes=game.shapes): one_eye_glitches.run(game.stage)
                return game
            self.assertIn(mock.call(narrower={"glow1-across1_one": [.8, .8], "glow1-across0_one": [1, 1]}), play().stage.note.call_args_list)
            for said, kind, changes in ((stages.Failed, "stays as round", {"ovals": {"across0", "across1"}}), (stages.Unknown, "round with a wide eye too", {"ovals": set()}), (stages.Unknown, "did not get wider", {"narrow": True})):
                with self.subTest(kind), self.assertRaisesRegex(said, kind): play(**changes)

    def test_a_player_who_moves_has_one_eye_as_asked_and_a_quick_hand_out_of_view_costs_none(self):
        class Moving(GlitchPlayer):
            by_each = {"0": .2, "1": .7}  # the part of the pairs with one eye while he brings a quick hand in, by own.each

            def count(self, pairs):
                now, new, self.counted = dict(one for one in self.told if len(one) == 2), pairs - self.counted, pairs
                self.ones += round(new * {"0": 0, "1": self.by_each[now.get("own.each", "1")], "2": self.obeys}[now.get("own.single", "1")])
            obeys, tie = 1, 0

            def answer(self, *words, **more):
                back = super().answer(*words, **more)
                return dict(back, one_eye_limbs={"arms": self.tie}) if words == ("vr", "status") else back

        def play(**changes):
            with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "moving"}), mock.patch.multiple(Moving, **{"obeys": 1} | changes): one_eye_glitches.run((game := Moving()).stage)
            return game
        game = play()
        notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(set(notes["rows"]), {f"{way}_{move}" for way in ("single0", "single2-rain2") for move in ("walk", "punch", "enter")} | {"single1-each0_enter", "single1-each1_enter"})
        self.assertEqual(len(list(game.stage.folder.glob("single2-rain2_punch_f*_left.png"))), one_eye_glitches.FRAMES)
        self.assertEqual(len(list(game.stage.folder.glob("single2-rain2_punch_large_f*_left.png"))), 3)
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_WAYS": "single=2,rain=2,arms=1;single=1,arms=1"}):
            notes = {key: value for call in play().stage.note.call_args_list for key, value in call.kwargs.items()}
            self.assertEqual(set(notes["rows"]), {f"{way}_{move}" for way in ("single2-rain2-arms1", "single1-arms1") for move in ("walk", "punch", "enter")}, "with the arms known each move is what he gets")
            with self.assertRaisesRegex(stages.Unknown, "says nothing of own.arms"): play(tie=-1)
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_WAYS": "single=1,arms=2", "DS2VR_TRIAL_MOVES": "walk"}):
            game = play()
            self.assertEqual({key for call in game.stage.note.call_args_list for key in call.kwargs.get("rows", ())}, {"single1-arms2_walk"}, "one move alone where only that is asked for")
            for burst in ("walk", "walk1", "walk2", "walk3"): self.assertEqual(len(list(game.stage.folder.glob(f"single1-arms2_{burst}_f*_left.png"))), one_eye_glitches.FRAMES, "a walk from four places in the swing of his arms")
            with self.assertRaisesRegex(stages.Unknown, "says nothing of own.arms"): play(tie=-1)
        for said, kind, changes in ((stages.Unknown, "though one was asked for", {"obeys": .5}), (stages.Failed, "asks for nothing beside an arm at rest", {"by_each": {"0": .2, "1": .2}})):
            with self.subTest(kind), self.assertRaisesRegex(said, kind): play(**changes)

    def test_the_sun_is_looked_for_where_it_stands_now(self):
        class Later(GlitchPlayer):  # 80 degrees to the right, for the clock has gone on
            def suns(self, pictures):
                name = Path((found := list(pictures))[0].filename).name
                return super().suns(found) if "sun_y" not in name or name.startswith("sun_y-80p5") else [9]
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "glow"}):
            game = Later()
            with mock.patch.multiple(one_eye_glitches, suns=game.suns, shapes=game.shapes): one_eye_glitches.run(game.stage)
        self.assertIn(mock.call(sun_at=(-80, 5)), game.stage.note.call_args_list)
        poses = [call.args[0] for call in game.stage.sim.call_args_list if call.args[0].startswith("head pose")]
        self.assertEqual(poses[-1], "head pose 0 1.7 0 -80 5 0", "and it is looked at there")

    def test_an_arm_that_does_not_give_way_on_a_full_card_fails_and_a_card_with_time_is_no_answer(self):
        def full(both=30, one=34.6, gives=True, times=1, drops=True):
            real = one_eye_glitches.weighed
            def paced(stage, status, seconds, moves):
                asks = game.near and game.hand_up
                way = asks and gives and [told[1] for told in game.told if told[0] == "own.yield"][-1] == "1"
                game.gave += times * way
                near, game.near = game.near, 0 if way and drops else game.near
                seen, cost = real(stage, status, seconds, moves)
                game.near = near
                return seen, cost | {"per_s": both if asks and not way else one}
            game = GlitchPlayer()
            with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "full"}), mock.patch.object(one_eye_glitches, "weighed", paced): one_eye_glitches.run(game.stage)
            return game
        game = full()
        told = [call.args[0] for call in game.stage.sim.call_args_list]
        self.assertLess(told.index("refresh 104"), len(told) - 1 - told[::-1].index("refresh 90"), "and the headset is as it was at the end")
        for said, kind, card in ((stages.Failed, "gives way", {"gives": False}), (stages.Failed, "from then on", {"drops": False}), (stages.Failed, "not to and fro", {"times": 5}), (stages.Unknown, "has time for both", {"both": 34.6}), (stages.Unknown, "too much for one eye", {"one": 30})):
            with self.subTest(kind), self.assertRaisesRegex(said, kind): full(**card)

    def test_dashes_that_come_with_every_other_pair_are_counted(self):
        pictures = [np.full((60, 80), 100.0) for _ in range(20)]
        for i, one in enumerate(pictures): one[10:50, 30:32] -= 40 * (i // 3 % 2)
        self.assertEqual(one_eye_glitches.dark(pictures), [80 * (i // 3 % 2) for i in range(20)])
        for found, wanted in zip(one_eye_glitches.turned(0, 1, -1, 90), (-1, 1, 0)): self.assertAlmostEqual(found, wanted)

    def test_pairs_with_both_eyes_are_told_apart_by_their_reason(self):
        before, after = {"one_eye_whys": {"riding": 4}}, {"one_eye_whys": {"riding": 4, "a fast turn": 8}}
        self.assertEqual([one_eye_share.whys(before, after), one_eye_share.whys({}, after), one_eye_share.whys({}, {})], [{"a fast turn": 8}, {"riding": 4, "a fast turn": 8}, {}])
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "aside", "DS2VR_TRIAL_YAWS": "0"}):
            game = GlitchPlayer()
            game.uncounted = True
            with self.assertRaisesRegex(stages.Failed, "counted for one reason"): one_eye_glitches.run(game.stage)

    def test_an_arm_in_view_has_both_eyes_only_where_that_is_asked_for(self):
        for said, kind, heeds in (stages.Failed, "while an arm rests in view", 0), (stages.Unknown, "with own.near 0 too", None):
            with self.subTest(kind), mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "near"}), mock.patch.object(GlitchPlayer, "heeds", heeds or 0), self.assertRaisesRegex(said, kind):
                game = GlitchPlayer()
                if heeds is None: game.watches = game.raised = True
                one_eye_glitches.run(game.stage)

    def test_a_minute_of_slow_looks_has_to_hold_the_pace(self):
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "minute"}):
            one_eye_glitches.run((game := GlitchPlayer()).stage)
            notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
            self.assertGreaterEqual(notes["rows"]["single1-room1-empty1"]["per_s"], 29.5)
            with mock.patch.object(GlitchPlayer, "PAIRS", 27), self.assertRaisesRegex(stages.Failed, "for a whole minute"): one_eye_glitches.run(GlitchPlayer().stage)
            (game := GlitchPlayer()).restless = True
            with self.assertRaisesRegex(stages.Failed, "a hand at rest is not taken for a quick one"): one_eye_glitches.run(game.stage)
            (game := GlitchPlayer()).restless = True
            with mock.patch.object(one_eye_glitches, "LIFTED", 1e9), self.assertRaisesRegex(stages.Failed, "for nearly the whole minute"): one_eye_glitches.run(game.stage)

    def test_each_half_of_the_minute_counts_by_itself(self):
        real = one_eye_glitches.weighed
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "minute", "DS2VR_TRIAL_WAYS": "single=1,near=1;single=1,near=0"}):
            one_eye_glitches.run((game := GlitchPlayer()).stage)
            row = game.stage.note.call_args.kwargs["rows"]["single1-near1"]
            self.assertGreater(row["up"]["whys"]["an arm in view"], .9 * row["up"]["pairs"])
            self.assertEqual(row["down"]["whys"], {}, "with his arms down nothing asks for both eyes")
            self.assertLess(row["down"]["pairs"] + row["up"]["pairs"], row["pairs"] - 25, "the lift counts for neither")

            def slow(stage, status, seconds, moves):  # both eyes for the arm are too much for this card, and the other half makes up for it in the mean
                seen, cost = real(stage, status, seconds, moves)
                return seen, cost | {"per_s": 27 if game.near and game.hand_up else 32}
            game = GlitchPlayer()
            with mock.patch.object(one_eye_glitches, "weighed", slow), self.assertRaisesRegex(stages.Failed, "in each half of it: .'single1-near1': 27"): one_eye_glitches.run(game.stage)
            (game := GlitchPlayer()).heeds = 0
            with self.assertRaisesRegex(stages.Unknown, "hardly in view"): one_eye_glitches.run(game.stage)

    def test_gloves_are_taken_at_the_same_place_of_their_way(self):
        ways = []
        def note(stage, name, count, size):
            ways.append((name, abs(math.sin(picture_sharp.HANDS * (stage.clock() - since)))))
            return real(stage, name, count, size)
        real = picture_sharp.order
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_FORMS": "4@80,2@80", "DS2VR_TRIAL_ALIVE": "1"}), mock.patch.object(picture_sharp, "order", note):
            since = (game := FormsPlayer()).stage.clock()
            picture_sharp.run(game.stage)
        self.assertTrue(all(out < .1 if name.endswith("_1") else out > .99 for name, out in ways) and len(ways) == 4, ways)

    def test_strokes_are_looked_for_on_foot_and_a_way_without_one_eye_is_no_answer(self):
        with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "strokes", "DS2VR_TRIAL_YAWS": "90", "DS2VR_TRIAL_WAYS": "single=1;single=0"}):
            game = GlitchPlayer()
            game.driving = game.riding_board = True
            with mock.patch.object(one_eye_glitches, "heading", side_effect=[30, 10]): one_eye_glitches.run(game.stage)
            self.assertFalse(game.driving, "he gets off the board")
            looks = [call.args[0] for call in game.stage.sim.call_args_list if call.args[0].startswith("head pose")]
            self.assertIn("head pose 0 1.7 0 50.00 12 0", looks, "and looks to the same place from there: 90 - 60, and 20 more to the left")
            game = GlitchPlayer()
            game.driving = True
            with self.assertRaisesRegex(stages.Unknown, "on foot or on the parked board"): one_eye_glitches.run(game.stage)
            game = GlitchPlayer()
            with mock.patch.object(GlitchPlayer, "count", lambda *_: None), self.assertRaisesRegex(stages.Unknown, "says nothing of one: .'single1_y90v60', 'single1_y90v140'."): one_eye_glitches.run(game.stage)

    def test_the_evening_is_held_for_every_turn_and_the_hour_is_given_back(self):
        with tempfile.TemporaryDirectory() as folder:
            (path := Path(folder) / "clock.py").write_text("import contextlib\nput = []\n@contextlib.contextmanager\ndef clock(stage):\n    stage.hours = put\n    yield put.append\n    put.append('back')\n")
            game = GlitchPlayer()
            with mock.patch.dict("os.environ", {"DS2VR_TRIAL_PART": "strokes", "DS2VR_TRIAL_YAWS": "90", "DS2VR_TRIAL_CLOCK": str(path), "DS2VR_TRIAL_HOURS": "17,18"}):
                one_eye_glitches.run(game.stage)
                self.assertEqual(game.stage.hours, [17] + [17] * 8 + ["back"], "the first dark sky is taken")
                with mock.patch.object(one_eye_glitches, "DUSK", 10): one_eye_glitches.run((bright := GlitchPlayer()).stage)
                self.assertEqual(bright.stage.hours, [17, 18] + [18] * 8 + ["back"], "and the last hour where none is dark")

    def test_thin_dark_strokes_are_counted_in_an_even_sky_and_not_in_a_tree(self):
        sky = np.full((300, 300), 120, np.uint8)
        struck, tree, low = sky.copy(), sky.copy(), sky.copy()
        struck[20:80, 100:102] = 60
        tree[:, 60:] = np.random.default_rng(1).integers(40, 130, (300, 240))
        low[200:280, 100:102] = 60
        self.assertEqual(one_eye_glitches.strokes([sky, struck, low]), [0, 120, 0])
        self.assertLess(one_eye_glitches.strokes([tree])[0], 200)

    def test_the_change_is_kept_at_each_moment_and_a_hand_that_is_not_seen_fails(self):
        self.assertTrue(callable(runpy.run_path(str(ROOT / "lab/trials/oneeyechange.py")).get("trial")), "the runner finds it")
        game = ChangePlayer()
        one_eye_change.run(game.stage)
        names = ["form0rest", "form2rest", "form2both0p1", "form2both1p5", "form2both4p5", "form2one0p2", "form2one0p8", "form2late"]
        self.assertEqual([len(list(game.stage.folder.glob(f"{name}_{turn}_f*_left.png"))) for name in names for turn in (1, 2)], [3] * 16)
        self.assertEqual(game.form, 4, "the game is left in the form that it opened in")
        with self.assertRaisesRegex(stages.Failed, "a quick one asks for both"): one_eye_change.run(ChangePlayer(deaf=True).stage)

    def test_the_larger_eyes_are_judged_by_their_pace_and_their_memory(self):
        game = FormsPlayer(takes=600)
        picture_whole.run(game.stage)
        self.assertEqual((game.form, game.stage.note.call_args_list[-1].kwargs["visits"]["whole_1"]["own_middle"]), (4, "made: the whole eye, 2688 x 3024"))
        for wrong, said in ((FormsPlayer(takes=900), "it takes 900 MB more"), (FormsPlayer(takes=600, keeps=60), "second visit takes 120 MB more"), (FormsPlayer(stuck=True), "larger in its form alone")):
            with self.assertRaisesRegex(stages.Failed, said): picture_whole.run(wrong.stage)

    def test_the_sharpness_filter_is_off_while_pictures_are_compared_and_comes_back(self):
        game, seen = FormsPlayer(), []
        game.panel.fit["sharpness_percent"] = 65  # set by hand: every opening has 0
        picture_forms.as_he_sees(lambda stage: seen.append(game.panel.fit["sharpness_percent"]))(game.stage)
        self.assertEqual((seen, game.panel.fit["sharpness_percent"]), ([0], 65))

    def test_the_larger_eyes_come_back_on_a_full_card_and_a_rule_that_asks_for_all_of_it_again_fails(self):
        game = FullCardPlayer()
        with game.patch: picture_whole.returns(game.stage)
        steps = game.stage.note.call_args.kwargs["steps"]
        self.assertEqual(([step["step"] for step in steps], steps[2]["free_mb"], len(game.fillers), game.form),
                         (["first", "away", "back", "stays", "ended", "sharp", "refused", "alone"], 1408, 0, 4))
        coarse = FullCardPlayer(falls=2.5)  # six bites leave 1280 MB, seven 960: the last one is taken back and halved
        with coarse.patch: picture_whole.returns(coarse.stage, (1270, 1120))
        self.assertEqual((coarse.stage.note.call_args.kwargs["steps"][2]["free_mb"], len(coarse.fillers)), (1120, 0))
        for wrong, said in ((FullCardPlayer(goes=False), "the larger eyes stayed"), (FullCardPlayer(leaves=300), "300 MB apart, at most 100")):
            with wrong.patch, self.assertRaisesRegex((stages.Failed, stages.Unknown), said): picture_whole.returns(wrong.stage)
        old = FullCardPlayer(asks=1700)
        with old.patch, self.assertRaisesRegex(stages.Failed, "come back on a card too full"): picture_whole.returns(old.stage)

    def test_the_larger_eyes_are_weighed_against_the_crisper_middle_and_ones_that_cost_too_much_fail(self):
        for more, passes in ((.5, True), (2, False)):
            game = WeighedPlayer(more)
            with game.patch:
                if passes: whole_cost.cost(game.stage)
                else:
                    with self.assertRaisesRegex(stages.Failed, r"costs the card \+2.0 ms"): whole_cost.cost(game.stage)
            notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
            self.assertEqual((len(notes["rows"]), notes["more_ms"]["usual"], game.form), (24, more, 4))
        stuck = WeighedPlayer(0, stuck=True)
        with stuck.patch, self.assertRaisesRegex(stages.Failed, "larger in its form alone"): whole_cost.cost(stuck.stage)

    def test_the_lean_passes_are_weighed_in_the_larger_form_and_ones_that_save_nothing_fail(self):
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_WAY": "lean=1", "DS2VR_TRIAL_FORM": "3"}):
            game = WeighedPlayer(1.5, saves=.5)
            with game.patch: whole_cost.cost(game.stage)
            notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
            self.assertEqual((notes["more_ms"]["usual"], game.form, game.lean), (-.5, 4, 1))
            self.assertEqual([len(list(game.stage.folder.glob(f"{name}_f*_left.png"))) for name in ("sharp1", "whole2", "whole3", "sharp4")], [3] * 4)
            game = WeighedPlayer(1.5, saves=-.1)
            with game.patch, self.assertRaisesRegex(stages.Failed, r"\+0.1 ms"): whole_cost.cost(game.stage)
            game = WeighedPlayer(1.5, stuck=True)
            with game.patch, self.assertRaisesRegex(stages.Failed, "larger in its form alone"): whole_cost.cost(game.stage)

    def test_the_compute_queue_is_weighed_by_the_pairs_of_a_full_card_and_one_that_gives_nothing_fails(self):
        for usual, gives, passes in (("0", 1.5, True), ("1", 1.5, True), ("1", 0, False)):
            game = BesidePlayer(needs=20, gives=gives)
            with self.subTest(usual=usual, gives=gives), mock.patch.dict(beside_cost.os.environ, DS2VR_TRIAL_USUAL=usual), self.card(14000):
                if passes: beside_cost.run(game.stage)
                else:
                    with self.assertRaisesRegex(stages.Failed, "at least 0.3 ms less"): beside_cost.run(game.stage)
                notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
                self.assertEqual((notes["refresh"], game.beside, game.refresh, game.form), (152, 0, 90, 4))
                for one in notes["gives"].values(): self.assertAlmostEqual(one["ms"], gives, delta=.15)

    def test_a_run_that_cannot_tell_what_the_switch_gives_is_unknown_and_neither_passes_nor_fails(self):
        for way, lacks, said in (("beside", "pairs", "too few waits"), ("lean", "larger", "the larger eyes"),
                                 ("lean", "free", "holds the pairs at 30"), ("lean", "card", "something other than the card")):
            game = BesidePlayer(gives=1.5, way=beside_cost.WAYS[way], lacks=lacks)
            with self.subTest(way=way, lacks=lacks), mock.patch.dict(beside_cost.os.environ, DS2VR_TRIAL_SWITCH=way), self.card(14000):
                with self.assertRaisesRegex(stages.Unknown, said): beside_cost.run(game.stage)
                self.assertEqual((game.beside, game.refresh, game.form), (int(way == "lean"), 90, 4))

    def test_the_shortest_run_has_no_pictures_and_four_pairs_of_visits(self):
        for way, gives, passes in (("lean", 1.5, True), ("quads", 1.5, True), ("lean", 0, False)):
            game = BesidePlayer(gives=gives, way=beside_cost.WAYS[way])
            with self.subTest(way=way, gives=gives), mock.patch.dict(beside_cost.os.environ, DS2VR_TRIAL_SWITCH=way, DS2VR_TRIAL_PICTURES="0", DS2VR_TRIAL_VISITS="8"), self.card(14000):
                if passes: beside_cost.run(game.stage)
                else:
                    with self.assertRaisesRegex(stages.Failed, "at least 0.2 ms less with picture.lean"): beside_cost.run(game.stage)
                notes = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}
                self.assertEqual((len(notes["gives"]["still"]["each"]), sum(name[0].isdigit() for name in notes["rows"]), len(list(game.stage.folder.glob("*.png"))), game.beside), (4, 16, 0, int(way in ("lean", "quads"))))
                self.assertAlmostEqual(notes["gives"]["looks"]["ms"], gives, delta=.05)

    def test_the_pictures_of_lean_stand_in_one_place_in_both_forms(self):
        game = BesidePlayer(way="picture.lean")
        with mock.patch.dict(beside_cost.os.environ, DS2VR_TRIAL_SWITCH="lean", DS2VR_TRIAL_PICTURES="1"), self.card(14000): beside_cost.run(game.stage)
        names = sorted({path.name.split("_f")[0] for path in game.stage.folder.glob("*_left.png")})
        self.assertEqual(names, sorted(f"form{form}-{turn}-{on}" for form in "34" for turn, on in enumerate(beside_cost.ORDER[:8])))
        self.assertEqual((game.beside, game.refresh, game.form), (1, 90, 4))

    def test_the_pictures_of_the_marked_plan_are_those_of_the_larger_eyes(self):
        game = BesidePlayer(way="own.quads")
        with mock.patch.dict(beside_cost.os.environ, DS2VR_TRIAL_SWITCH="quads", DS2VR_TRIAL_PICTURES="1"), self.card(14000): beside_cost.run(game.stage)
        rows = {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}["rows"]
        self.assertEqual([(name, row["larger"]) for name, row in rows.items()], [(f"at rest {turn}-{on}", True) for turn, on in enumerate((0, 1, 1, 0))])
        self.assertEqual((game.form, game.beside), (4, 1))

    def card(self, used):
        return mock.patch.object(beside_cost.gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": used}))

    def test_the_compute_queue_is_not_weighed_on_a_card_that_is_too_full(self):
        game = BesidePlayer()
        with self.card(15700), self.assertRaisesRegex(stages.Unknown, "15700 MB"): beside_cost.run(game.stage)
        self.assertEqual((game.beside, game.refresh), (0, 90))

    def test_the_shimmer_is_kept_in_both_forms_in_turns(self):
        game = FormsPlayer()
        whole_cost.calm(game.stage, turns=2)
        kept = sorted({path.name.split("-")[1] for path in game.stage.folder.glob("vs-way*_left.png")})
        self.assertEqual((kept, len(list(game.stage.folder.glob("vs-way3n01-slowfar_*_left.png"))), game.form), (["way3n01", "way3n02", "way4n00", "way4n03"], 7, 4))
        with self.assertRaisesRegex(stages.Failed, "the form that was asked for"): whole_cost.calm(FormsPlayer(stuck=True).stage, turns=2)


if __name__ == "__main__":
    unittest.main()
