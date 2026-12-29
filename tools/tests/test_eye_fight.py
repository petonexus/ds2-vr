"""Approaching a target and moving the hands do not count as evidence of a fight."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import gpu_meter
import one_eye_share
import stage as stages
from fake_foe import FoePlayer


class Fighter(FoePlayer):
    def __init__(self, *, misses=False, rate=30, target=True, glove=False):
        super().__init__(foe=(-2797., -1400.) if target else None, at=(-2800., -1400.))
        self.glove = glove
        self.form, self.rate, self.misses, self.blows, self.reaching = "4", rate, misses, 0, set()

    def simulate(self, *lines):
        super().simulate(*lines)
        for command in lines:
            if " grip pose " in command:
                far = float(command.split()[6]) < -.53
                side = command.split()[1]
                if far and side not in self.reaching: self.blows += 1
                if far: self.reaching.add(side)
                else: self.reaching.discard(side)

    def ask(self, *words):
        if words[:2] == ("set", "picture.form"):
            self.form = words[2]
            return {"ok": True}
        if words[:2] == ("vr", "share"): return {"ok": True}
        if words == ("fists", "glove"): return {"ok": True, "hits": [0, 0], "effects": [self.blows if self.glove else 0, 0]}
        found = super().ask(*words)
        if words == ("fists", "status"):
            return found | {"thrown": self.blows, "all": {"by_fist": 0 if self.misses else self.blows},
                            "in_reach": bool(found.get("nearest"))}
        if words != ("vr", "status"): return found
        pairs, step = round(self.time * self.rate), round(1e6 / self.rate)
        single = pairs if self.form == "2" else 0
        middle = {"2": "made: what each eye is shown, 2688 x 3024", "3": "made: the whole eye, 2688 x 3024", "4": "made"}
        return found | {"pairs": pairs, "one_eye_single": single, "one_eye_made": single, "one_eye": self.form == "2",
                        "card_busy_percent": 77.1, "game_memory": {"game_draws_percent": 72.5, "paging_percent": .1},
                        "own_frames": True, "own_made": 2 * pairs, "eye_percent": 80, "sharpness_percent": 0,
                        "picture_form": {"2": "one_eye", "3": "whole", "4": "sharp"}[self.form],
                        "own_middle": middle[self.form], "own_middles": pairs*3, "display_period_ns": 11_111_111,
                        "own_pace": "the mod's", "pair_limit_hz": 30, "eye_width": 1792, "eye_height": 2016,
                        "display_pulses": {"new_every": [0, 0, 0, pairs, 0, 0, 0, 0]},
                        "pair_load": {"last_pair": pairs, "last_pairs": [[step, 1, 1, 1]] * min(100, pairs)}}


class Fight(unittest.TestCase):
    @staticmethod
    def notes(game):
        return {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}

    def play(self, game, route="camp", first="r", *, form="2", glove=True):
        import eye_fight
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_FORM": form, "DS2VR_TRIAL_GLOVE": str(int(glove)),
                                          "DS2VR_TRIAL_ROUTE": route, "DS2VR_TRIAL_FIRST": first}), \
                mock.patch.object(gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": 14000})), \
                mock.patch.object(one_eye_share, "CardTime", lambda: mock.Mock(read=lambda: ({}, 0, 0))):
            try: eye_fight.run(game.stage)
            finally:
                self.assertTrue(game.stage.context["restore_private_scene"])
                self.assertEqual(game.form, "4")
                self.assertFalse(game.stage.look.called)
        return self.notes(game)

    def test_close_guard_releases_forward_on_a_turn_and_checks_the_new_position_before_stepping(self):
        import eye_fight
        game = Fighter()
        game.room = 0.
        person = eye_fight.Walker(game.stage, mock.Mock())
        route = eye_fight.Route(game.stage, person, "nearest")
        person.act(.16, walk=(0, 1))
        self.assertEqual(game.push, (0, 1))
        start = game.at
        old = [start[0] + 3, start[1] + 3, 110.]
        self.assertGreater(eye_fight.approach(game.stage, route, old, eye_fight.READY), eye_fight.READY)
        self.assertEqual(game.push, (0, 0), "a thumb turn did not stop the previous forward input")
        self.assertEqual(game.at, start, "a turn cannot send the next step towards a stale target")
        self.assertEqual((game.room, game.thumb), (45., 0))
        fresh = [start[0] + .5, start[1] + .5, 110.]
        self.assertLess(eye_fight.approach(game.stage, route, fresh, eye_fight.READY), eye_fight.READY)
        self.assertEqual(game.at, start)
        eye_fight.approach(game.stage, route, old, eye_fight.READY)
        self.assertEqual(game.push, (0, 1), "a fresh target in the same direction still permits one step")
        self.assertGreater(game.at[1], start[1])

    def shifted_guard(self, where, distance, *, mode="nearest", wrong_height=0, ready=True, glove=False):
        """The opponent moves once. Track whether the hand extended before the next approach."""
        import eye_fight
        game, ticks, shifts, stale = Fighter(), iter(range(1, 5000)), [], []
        game.room = 0.
        original_release, original_face, original_act = eye_fight.release_for_next, eye_fight.Route.face, eye_fight.Walker.act
        def move():
            if not shifts:
                shifts.append(game.time)
                game.foe = (game.at[0] + distance, game.at[1])

        def opened(stage, person, hands):
            original_release(stage, person, hands)
            if where == "ready":
                move()
            elif where == "turn":
                person.waiting_for_turn = True

        def turned(route, target, side=0):
            answer = original_face(route, target, side)
            if getattr(route.person, "waiting_for_turn", False):
                move()
            return answer

        def acted(person, seconds, **go):
            if seconds == .21 and len(shifts) == 1:
                stale.append(game.time)
            original_act(person, seconds, **go)
            if seconds == .28 and where == "guard":
                move()
            elif shifts and len(shifts) == 1 and (go.get("walk") == (0, 1) or "fist_l" in go and go["fist_l"] == go["fist_r"] == (0, 0)):
                shifts.append(game.time)

        def asked(*words):
            result = game.ask(*words)
            if words == ("fists", "status") and len(shifts) == 1:
                result["in_reach"] = ready
                result["nearest"][2] += wrong_height
            return result

        game.stage.ask.side_effect = asked
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_CLOSE_GUARD": "1", "DS2VR_TRIAL_FREE_HANDS": "1"}), \
                mock.patch.object(eye_fight, "hand_sample", side_effect=lambda _: FreeFists.sample(next(ticks))), \
                mock.patch.object(eye_fight, "release_for_next", side_effect=opened), \
                mock.patch.object(eye_fight.Route, "face", turned), mock.patch.object(eye_fight.Walker, "act", acted):
            notes = self.play(game, route=mode, form="3", glove=glove)
        self.assertTrue(shifts)
        return notes, stale

    def test_close_guard_takes_an_extra_step_before_the_opponent_recoils(self):
        for distance in (.98, 1.099):
            with self.subTest(distance=distance):
                notes, stale = self.shifted_guard("ready", distance)
                self.assertFalse(stale, "a blow started while the opponent was already at the edge of reach")
                self.assertEqual(notes["free_hands"][0]["retry"]["when"], "ready")
                self.assertEqual([h["attempt"] for h in notes["free_hands"][:2]], [1, 1])
                self.assertEqual(notes["strikes"][0]["side"], "r")
                self.assertTrue(any(p["kind"] == "step start" for p in notes["contact_path"]))
                self.assertEqual(notes["fight"]["detail"], "made: the whole eye, 2688 x 3024")

    def test_close_guard_refreshes_the_opponent_after_turning_before_closing_the_fist(self):
        notes, stale = self.shifted_guard("turn", 2.63, mode="camp")
        self.assertFalse(stale, "the target crossed during the turn")
        self.assertEqual(notes["free_hands"][0]["retry"]["when"], "turn")
        self.assertNotIn("guard", notes["free_hands"][0])
        self.assertTrue(notes["strikes"][0]["confirmed"])

    def test_close_guard_withholds_a_stale_swing_and_reopens_the_same_hand(self):
        for distance, height, ready in ((1.39, 0., True), (.7, 1.4, True), (.7, 0., False)):
            with self.subTest(distance=distance, height=height, ready=ready):
                notes, stale = self.shifted_guard("guard", distance, wrong_height=height, ready=ready)
                self.assertFalse(stale, "the guard itself already showed that the target had moved")
                first, retry = notes["free_hands"][:2]
                self.assertEqual((first["attempt"], retry["attempt"], retry["side"]), (1, 1, "r"))
                self.assertEqual(first["retry"]["when"], "guard")
                self.assertNotIn("after_stroke", first)
                self.assertTrue(notes["strikes"][0]["confirmed"])
                self.assertEqual(notes["strikes"][0]["counts_before"]["thrown"], 0)

    def test_close_guard_is_not_used_for_the_original_glove_route(self):
        notes, stale = self.shifted_guard("ready", .98, glove=True)
        self.assertTrue(stale)
        self.assertNotIn("retry", notes["free_hands"][0])

    def test_real_contacts_with_brief_recovery_in_each_form_need_no_glove(self):
        class Recoil(Fighter):
            def simulate(self, *lines):
                before = self.blows
                super().simulate(*lines)
                if self.blows != before:
                    self.foe = (self.at[0] + 1.7, self.at[1])
            def ask(self, *words):
                if words == ("fists", "glove"): raise AssertionError("no glove diagnostic")
                return super().ask(*words)

        for number, name in (("2", "one_eye"), ("3", "whole"), ("4", "sharp")):
            with self.subTest(form=number):
                notes = self.play(Recoil(), route="nearest", form=number, glove=False)
                fight = notes["fight"]
                self.assertEqual(fight["form"], name)
                self.assertGreaterEqual(fight["hits"], 3)
                self.assertGreaterEqual(fight["seconds"], 4)
                self.assertGreater(fight["recoveries"], 0)
                self.assertTrue(notes["contact_path"])
                self.assertIn("p95_ms", fight)
                self.assertEqual(fight["load"]["worst_1s_pairs"], 30)
                self.assertEqual(fight["hitches"], 0)
                self.assertNotIn("glove_check", notes)

    def test_chase_in_the_middle_cannot_join_two_short_fights(self):
        class Chase(Fighter):
            def simulate(self, *lines):
                before = self.blows
                super().simulate(*lines)
                if self.blows == 2 and before == 1:
                    self.foe = (self.at[0]+8, self.at[1])
            def ask(self, *words):
                reply = super().ask(*words)
                if words == ("fists", "status"): reply["all"]["by_fist"] = min(4, self.blows)
                return reply
        game = Chase()
        with self.assertRaises(stages.Unknown): self.play(game, route="nearest", glove=False)
        notes = self.notes(game)
        self.assertEqual([b["hits"] for b in notes["bouts"]], [2, 2])
        self.assertTrue(any(link["reason"] for link in notes["contact_links"]))
        self.assertNotIn("fight_check", notes)

    def test_close_endpoints_cannot_hide_a_detour_missing_target_or_long_wait(self):
        import eye_fight
        def sample(t, x=0, d=.8):
            return dict(time=t, at=[x, 0, 0], target=[x+d, 0, 0])
        ordinary = [sample(i*.1) for i in range(21)]
        self.assertIsNone(eye_fight.bridge(ordinary)["reason"])
        for name, points in (
                ("return", ordinary[:5]+[sample(.5, .6), sample(.6, 1.2), sample(.7, .6)]+ordinary[8:]),
                ("far", ordinary[:5]+[sample(.5, d=4)]+ordinary[6:]),
                ("above", ordinary[:5]+[sample(.5) | {"target": [0, 0, 3]}]+ordinary[6:]),
                ("missing", ordinary[:5]+[sample(.5) | {"target": None}]+ordinary[6:]),
                ("time", ordinary[:3]+ordinary[9:]),
                ("stall", [sample(i*.1) for i in range(46)])):
            with self.subTest(fault=name):
                self.assertTrue(eye_fight.bridge(points)["reason"])

    def test_a_real_second_is_not_a_fixed_count_of_thirty_pairs(self):
        import eye_fight
        waits = [25000]*30 + [50000]*20 + [25000]*30
        seen = [dict(time=0., pair_load=dict(last_pair=1, last_pairs=[[25000, 1, 1, 1]])),
                dict(time=2.5, pair_load=dict(last_pair=1+len(waits), last_pairs=[[us, 1, 1, 1] for us in [25000, *waits]]))]
        load = eye_fight.load(seen)
        self.assertEqual(load["worst_1s_pairs"], 20)
        self.assertAlmostEqual(load["slowest_30_per_s"], 24, delta=.01)

    def test_reject_incorrect_real_picture_even_with_a_good_average(self):
        class Wrong(Fighter):
            def ask(self, *words):
                answer = super().ask(*words)
                if words == ("vr", "status") and self.blows == 2:
                    answer[key] = bad
                return answer
        for form, key, bad in (("2", "sharpness_percent", 9), ("3", "eye_percent", 79),
                               ("4", "own_middle", "not made"), ("3", "pair_limit_hz", 36),
                               ("3", "display_period_ns", 12500000), ("4", "eye_width", 1280),
                               ("3", "own_middle", "made"), ("4", "picture_form", "one_eye")):
            with self.subTest(form=form, field=key):
                game = Wrong()
                with self.assertRaises(stages.Unknown): self.play(game, form=form, glove=False)
                self.assertNotIn("fight_check", self.notes(game))

    def test_count_every_display_hitch_even_when_several_fall_in_one_poll(self):
        class Hitches(Fighter):
            def ask(self, *words):
                answer = super().ask(*words)
                if words == ("vr", "status") and self.blows >= 2:
                    bins = answer["display_pulses"]["new_every"]
                    bins[3] -= 4
                    bins[4:] = [1, 2, 0, 1]
                return answer
        result = self.play(Hitches(), form="3", glove=False)["fight"]
        self.assertEqual(result["hitches"], 3)
        self.assertEqual(result["new_every"][4:], [1, 2, 0, 1])
        self.assertEqual(result["over_three_pulses"], 4)

    def test_free_fists_avoid_the_cargo_triggers_from_the_first_guard_on(self):
        import eye_fight
        ticks = iter(range(1, 1000))
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_FREE_HANDS": "1"}), \
                mock.patch.object(eye_fight, "hand_sample", side_effect=lambda _: FreeFists.sample(next(ticks))), \
                mock.patch.object(eye_fight, "strike", wraps=eye_fight.strike) as strokes:
            notes = self.play(Fighter(), route="nearest")
        self.assertGreaterEqual(strokes.call_count, 2)
        self.assertTrue(all(call.kwargs["regrip"] for call in strokes.call_args_list))
        for sample in notes["free_hands"]:
            self.assertLess(sample["ready"]["tick"], sample["guard"]["tick"])

    def test_only_a_retry_of_the_same_gesture_can_keep_both_grips_open(self):
        import eye_fight
        original = eye_fight.release_for_next
        game, ticks = Fighter(), iter(range(1, 1000))
        def recoil(stage, person, hands):
            original(stage, person, hands)
            if hands["attempt"] == 1 and releases.call_count == 1:
                game.foe = game.at[0] + 1.6, game.at[1]
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_FREE_HANDS": "1"}), \
                mock.patch.object(eye_fight, "hand_sample", side_effect=lambda _: FreeFists.sample(next(ticks))), \
                mock.patch.object(eye_fight, "release_for_next", side_effect=recoil) as releases:
            notes = self.play(game, route="nearest", form="3", glove=False)
        log = notes["free_hands"]
        self.assertEqual([h["attempt"] for h in log[:3]], [1, 1, 2])
        self.assertEqual([i for i, h in enumerate(log) if h.get("kept_open")], [1])
        retry = log[1]
        self.assertLess(log[0]["ready"]["tick"], retry["before_open"]["tick"])
        self.assertLess(retry["before_open"]["tick"], retry["ready"]["tick"])
        self.assertLess(retry["ready"]["tick"], retry["guard"]["tick"])
        self.assertEqual(retry["after_open"], retry["ready"])
        self.assertGreaterEqual(notes["fight"]["hits"], 3)

    def test_a_brief_gap_in_the_target_list_can_recover_only_before_timing(self):
        import eye_fight
        original = eye_fight.Route.somebody
        for limited in (True, False):
            game, calls = Fighter(), []
            def missing(route):
                calls.append(game.time)
                return original(route) if limited and len(calls) > 3 else None
            with mock.patch.object(eye_fight.Route, "search", return_value=True), mock.patch.object(eye_fight.Route, "somebody", missing):
                if limited:
                    notes = self.play(game, route="nearest")
                    self.assertEqual(notes["fight_check"]["outcome"], "passed")
                    self.assertGreater(calls[3] - calls[0], .15)
                else:
                    with self.assertRaisesRegex(stages.Unknown, "lost the opponent"):
                        self.play(game, route="nearest")
                    self.assertLessEqual(calls[-1] - calls[0], 2)
                    self.assertFalse(game.blows)

    def test_a_single_hit_is_unknown_but_keeps_timing_locations_and_the_first_left_glove(self):
        class Single(Fighter):
            def ask(self, *words):
                if words == ("fists", "glove"):
                    n = int(self.blows > 0)
                    return {"effects": [n, 0], "hits": [n, 0], "sphere_damage": [-n, 99]}
                answer = super().ask(*words)
                if words == ("fists", "status"):
                    answer["all"]["by_fist"] = min(1, self.blows)
                return answer

        game = Single()
        with self.assertRaisesRegex(stages.Unknown, "hits"): self.play(game, route="nearest", first="l")
        notes = self.notes(game)
        self.assertNotIn("fight_check", notes)
        self.assertEqual(notes["fight"]["hits"], 1)
        self.assertAlmostEqual(notes["fight"]["per_s"], 30, delta=.2)
        self.assertEqual(notes["departure"]["at"], [-2800., -1400., 110.])
        self.assertEqual(notes["departure"]["route"], "nearest")
        self.assertEqual(notes["engagement"]["target"], [-2797., -1400., 110.])
        self.assertEqual([s["side"] for s in notes["strikes"][:2]], ["l", "r"])
        self.assertEqual(notes["strikes"][0]["glove"], {"effects": [1, 0], "hits": [1, 0], "damage": [-1, None]})
        self.assertEqual(notes["strikes"][1]["glove"]["damage"], [None, None])

    def test_the_camp_does_not_chase_a_distant_enemy_on_the_other_side_of_the_map(self):
        import eye_fight
        game = Fighter()
        with mock.patch.object(eye_fight.Hunt, "somebody", return_value=[-2181., -847., 216.]):
            self.assertIsNone(eye_fight.Route(game.stage, None, "camp").somebody())
            self.assertIsNotNone(eye_fight.Route(game.stage, None, "nearest").somebody())
        self.assertEqual(eye_fight.Route(game.stage, None, "camp").somebody(), [-2797., -1400., 110.])

    def test_an_obstacle_during_the_long_approach_does_not_block_the_session(self):
        import eye_fight
        game = Fighter()
        route = eye_fight.Route(game.stage, None, "nearest")
        self.assertEqual(route.around([1, 2], 180), 0)
        game.wait(2.2)
        self.assertEqual(route.around([3, 4], 80), 0)
        game.wait(2.2)
        self.assertEqual(route.around([3, 4], 80), 70)
        game.wait(.8)
        self.assertEqual(route.around([3, 6], 79), 70)
        game.wait(1.4)
        self.assertEqual(route.around([3, 10], 78), 0)
        game.wait(2.2)
        self.assertEqual(route.around([3, 10], 78), -70)
        self.assertEqual(route.around([3, 10], 1.2), 0)
        game.wait(5)
        self.assertEqual(route.around([3, 10], 2.9), 0)

    def test_on_the_way_to_a_fight_only_the_fight_enters_the_clock(self):
        import eye_fight
        game = Fighter()
        watch = eye_fight.Watch(game.stage)
        with mock.patch.object(gpu_meter, "held", return_value=8300):
            watch()
            game.wait(3)
            watch()
        self.assertEqual(len(watch.trail), 2)
        self.assertAlmostEqual(watch.trail[1]["pairs"] - watch.trail[0]["pairs"], 90, delta=2)
        self.assertEqual(watch.trail[0]["xyz"], [-2800., -1400., 110.])
        self.assertNotIn("fight", self.notes(game))
        self.assertFalse(watch.seen)

    def test_photograph_only_the_first_glove_and_do_not_time_the_captures(self):
        def capture(stage, name, throw):
            self.assertEqual(name, "glove-first-l")
            throw()
            stage.pause(2)
        game = Fighter(glove=True)
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_FLASH": "1"}), mock.patch("glove_punch.capture", side_effect=capture) as shot:
            with self.assertRaisesRegex(stages.Unknown, "untimed"): self.play(game, route="nearest", first="l")
        shot.assert_called_once()
        notes = self.notes(game)
        self.assertEqual(notes["glove_capture"]["side"], "l")
        self.assertEqual(notes["glove_capture"]["glove"]["effects"], [1, 0])
        self.assertNotIn("fight", notes)

    def test_timed_fight_reaches_both_hands(self):
        notes = self.play(Fighter())
        self.assertGreaterEqual(notes["fight"]["hits"], 2)
        self.assertAlmostEqual(notes["fight"]["per_s"], 30, delta=.2)
        self.assertEqual({stroke["side"] for stroke in notes["strikes"]}, {"l", "r"})
        self.assertTrue(all("hits" in stroke["after"] for stroke in notes["strikes"]))

    def test_the_hits_must_belong_to_two_distinct_thrown_gestures_in_reach(self):
        class Unconfirmed(Fighter):
            def ask(self, *words):
                answer = super().ask(*words)
                if words == ("fists", "status"):
                    if fault == "one": answer["all"]["by_fist"] = 2 * min(1, self.blows)
                    if fault == "game": answer["all"] = {"by_game": self.blows}
                    if fault == "no gesture": answer["thrown"] = 0
                    if fault == "out of reach": answer["in_reach"] = False
                    if fault == "stale": answer.pop("in_reach", None)
                    if fault == "above" and "nearest" in answer: answer["nearest"][2] += 5
                return answer
        for fault in ("one", "game", "no gesture", "out of reach", "stale", "above"):
            with self.subTest(fault=fault):
                game = Unconfirmed()
                with self.assertRaisesRegex(stages.Unknown, "hits"): self.play(game, route="nearest")
                notes = self.notes(game)
                self.assertNotIn("fight_check", notes)
                self.assertGreaterEqual(len(notes["strikes"]), 2)
                self.assertGreaterEqual(notes["landed"]["by_fist"] + notes["landed"]["by_game"], 2)
                self.assertIn("glove", notes["strikes"][0])

    def test_hitting_twice_then_swinging_at_empty_air_cannot_prove_four_seconds_of_fighting(self):
        class Early(Fighter):
            def ask(self, *words):
                answer = super().ask(*words)
                if words == ("fists", "status"): answer["all"]["by_fist"] = min(2, self.blows)
                return answer
        game = Early()
        with self.assertRaisesRegex(stages.Unknown, "four seconds"): self.play(game, route="nearest")
        notes = self.notes(game)
        self.assertNotIn("fight_check", notes)
        self.assertEqual(notes["fight"]["hits"], 2)
        self.assertLess(notes["fight"]["seconds"], 4)
        self.assertGreater(len(notes["strikes"]), 5)
        self.assertEqual(notes["landed"]["thrown"], game.blows)

    def test_the_fight_needs_one_eye_drawn_and_the_other_made_throughout(self):
        class Missing(Fighter):
            def ask(self, *words):
                answer = super().ask(*words)
                if words == ("vr", "status"): answer[missing] //= 2
                return answer
        for missing in ("one_eye_single", "one_eye_made"):
            with self.subTest(missing=missing):
                game = Missing()
                with self.assertRaisesRegex(stages.Failed, "one eye"): self.play(game)
                self.assertIn("landed", self.notes(game))
                self.assertNotIn("fight_check", self.notes(game))

    def test_interrupted_bout_keeps_completed_strikes_and_glove_readings(self):
        class Lost(Fighter):
            def ask(self, *words):
                if words == ("path", "stop"): raise stages.Broken("could not stop")
                if words[:1] == ("path",) and self.blows >= 3: raise stages.Unknown("lost the path")
                return super().ask(*words)
        game = Lost()
        with self.assertRaisesRegex(stages.Unknown, "lost the path"): self.play(game, route="nearest")
        notes = self.notes(game)
        self.assertNotIn("fight_check", notes)
        self.assertGreaterEqual(len(notes["strikes"]), 2)
        self.assertGreaterEqual(notes["landed"]["by_fist"], 2)
        self.assertIn("hits", notes["strikes"][0]["after"])
        self.assertIn("could not stop", str(notes["cleanup_errors"]))
        game.stage.ask.assert_any_call("vr", "share", "auto")
        game.stage.sim.assert_any_call("fov profile")

    def test_cleanup_failure_alone_prevents_a_pass(self):
        class CannotStop(Fighter):
            def ask(self, *words):
                if words == ("path", "stop"): raise stages.Broken("could not stop")
                return super().ask(*words)
        with self.assertRaisesRegex(stages.Broken, "could not stop"): self.play(CannotStop())

    def test_load_and_slowest_thirty_pairs_exclude_the_walk_and_glove_pictures(self):
        load = self.play(Fighter())["fight"]["load"]
        self.assertEqual(load["busy_percent"], [77.1, 77.1])
        self.assertEqual(load["game_percent"], [72.5, 72.5])
        self.assertEqual(load["peak_paging_percent"], .1)
        self.assertAlmostEqual(load["slowest_30_per_s"], 30, delta=.1)

    def test_unknown_without_a_landed_punch_and_failed_below_thirty(self):
        with self.assertRaisesRegex(stages.Unknown, "hits"): self.play(Fighter(misses=True))
        with self.assertRaisesRegex(stages.Failed, "30 pairs"): self.play(Fighter(rate=25))

    def test_glove_pictures_only_after_timing_and_only_for_a_glove(self):
        def optional(stage):
            self.assertTrue(any(call.kwargs.get("fight") for call in stage.note.call_args_list))
            stage.pause(8)
            stage.unknown("the opponent moved away")
        with mock.patch("glove_punch.run", side_effect=optional) as check:
            self.assertEqual(self.play(Fighter())["glove_check"]["outcome"], "unknown")
            check.assert_not_called()
            notes = self.play(Fighter(glove=True))
            self.assertIn("moved away", notes["glove_check"]["why"])
            self.assertLess(notes["fight"]["seconds"], 20)
            check.assert_called_once()
            check.side_effect = stages.Failed("unequal damage")
            with self.assertRaisesRegex(stages.Failed, "unequal damage"): self.play(Fighter(glove=True))
            check.side_effect = None
            self.assertEqual(self.play(Fighter(glove=True))["glove_check"]["outcome"], "passed")


class FreeFists(unittest.TestCase):
    @staticmethod
    def sample(tick, *, holds=False, near=(False, False)):
        return dict(tick=tick, action=1, holding=[False, holds], cargo=[False, holds], near=list(near),
                    slots_empty=not holds, triggers=[0, 0])

    def test_open_retry_needs_two_fresh_empty_samples_and_both_grips_open(self):
        import eye_fight
        for fault in (None, "held", "stale approach", "stale stop", "near", "slot", "trigger", "grip", "action"):
            with self.subTest(fault=fault):
                stage, person = mock.Mock(), mock.Mock()
                stage.clock.return_value = 0.
                person.fist = {"l": (0, 0), "r": (1 if fault == "grip" else 0, 0)}
                before = self.sample(10 if fault == "stale approach" else 20, holds=fault == "held")
                at_rest = self.sample(20 if fault == "stale stop" else 30, near=(fault == "near", False))
                if fault == "slot": at_rest["slots_empty"] = False
                if fault == "trigger": before["triggers"][0] = 1
                if fault == "action": at_rest["action"] = 14
                notes = dict(retry_tick=10, stopping=before)
                with mock.patch.object(eye_fight, "hand_sample", side_effect=[at_rest, self.sample(40)]):
                    eye_fight.release_for_next(stage, person, notes)
                if fault:
                    person.act.assert_called_once_with(.18, fist_l=(0, 0), fist_r=(0, 0), walk=(0, 0))
                    self.assertFalse(notes.get("kept_open"))
                    self.assertEqual(notes["ready"]["tick"], 40)
                else:
                    person.act.assert_not_called()
                    self.assertTrue(notes["kept_open"])
                    self.assertEqual(notes["ready"], at_rest)

    def test_an_open_retry_does_not_replace_confirmation_at_guard(self):
        import eye_fight
        stage, route = Fighter().stage, mock.Mock()
        route.face.return_value = 0
        for guard in (self.sample(30), self.sample(40, holds=True), self.sample(40, near=(False, True))):
            with self.subTest(guard=guard), mock.patch.object(eye_fight, "hand_sample", return_value=guard), \
                    self.assertRaisesRegex(stages.Unknown, "fresh free hand"):
                eye_fight.strike(stage, route, (-2799.3, -1400., 110.), "l", False, .7, regrip=True,
                                 hands=dict(kept_open=True, ready=self.sample(30)))

    def test_opens_at_rest_and_steps_away_from_the_cargo_before_trying_again(self):
        import eye_fight
        stage, person, notes = mock.Mock(), mock.Mock(), {}
        stage.clock.return_value = 0.
        with mock.patch.object(eye_fight, "hand_sample", side_effect=[
                self.sample(10, holds=True), self.sample(20, near=(False, True)), self.sample(30)]):
            eye_fight.release_for_next(stage, person, notes)
        calls = person.act.call_args_list
        self.assertEqual(calls[0].kwargs, {"fist_l": (0, 0), "fist_r": (0, 0), "walk": (0, 0)})
        self.assertLess(calls[1].kwargs["walk"][0], 0)
        self.assertEqual(calls[2].kwargs["walk"], (0, 0))
        self.assertEqual(notes["ready"]["near"], [False, False])

    def test_stale_or_busy_hands_do_not_authorize_another_gesture(self):
        import eye_fight
        for found in (self.sample(10), self.sample(20, holds=True)):
            stage, person, notes = mock.Mock(), mock.Mock(), {}
            stage.clock.side_effect = [0., 3.]
            stage.unknown.side_effect = stages.Unknown("hands did not become free")
            with self.subTest(found=found), mock.patch.object(eye_fight, "hand_sample", side_effect=[self.sample(10), found]), \
                    self.assertRaisesRegex(stages.Unknown, "hands did not become free"):
                eye_fight.release_for_next(stage, person, notes)
            person.act.assert_called_once()  # quiet release only

    def test_normal_guard_uses_both_triggers_but_free_fists_close_only_the_active_grip(self):
        import eye_fight
        stage, route = Fighter().stage, mock.Mock()
        route.face.return_value = 0
        route.person.gap = route.person.step = 0
        route.person.miss.side_effect = lambda pose: pose
        target = (-2799.3, -1400., 110.)
        frame = [0] * 20 + [-2800., -1400., 110.]
        with mock.patch.object(eye_fight, "row", return_value=frame), \
                mock.patch.object(eye_fight, "hand_sample", side_effect=[self.sample(10), self.sample(20)]):
            eye_fight.strike(stage, route, target, "r", False, .7)
            first = route.person.act.call_args_list[0].kwargs
            route.person.act.reset_mock()
            eye_fight.strike(stage, route, target, "l", False, .7, regrip=True, hands={})
            second = route.person.act.call_args_list[0].kwargs
        self.assertEqual((first["fist_l"], first["fist_r"]), ((1, .92), (1, .92)))
        self.assertEqual((second["fist_l"], second["fist_r"]), ((1, 0), (0, 0)))
        self.assertEqual(first["head"], second["head"])


if __name__ == "__main__":
    unittest.main()
