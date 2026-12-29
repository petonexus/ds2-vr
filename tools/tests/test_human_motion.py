"""The motion of a person, checked on the lines that reach the simulator."""
import math
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_motion as human
import stage as stages
from fake_player import rotate, turned


class Bench:
    """A stage that keeps what the simulated player was told, and when."""

    def __init__(self, slow=0):
        self.time, self.slow, self.sent = 0.0, slow, []
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.clock = lambda: self.time
        self.stage.pause.side_effect = self.wait
        self.stage.sim.side_effect = self.stage.sim_sample.side_effect = self.take

    def wait(self, seconds):
        self.time += seconds

    def take(self, *lines):
        self.sent.append((self.time, {" ".join(line.split()[:3 if "pose" in line and "hand" in line else 2]):
                                      [float(n) for n in line.split() if n.replace(".", "").replace("-", "").isdigit()] for line in lines}))
        self.time += self.slow

    def track(self, name):
        return [(t, said[name]) for t, said in self.sent if name in said]


class Walker:
    """A stage whose player stands `away` metres before the place where his trial began. `slides` lets a stick back take him farther."""

    def __init__(self, away, slides=False, blind=False):
        self.start, self.away, self.slides, self.blind = None if blind else ([0, 0], 0), away, slides, blind
        self.push, self.time, self.pushed, self.note = 0, 0.0, 0, mock.Mock()

    def place(self):
        return None if self.blind else ([0, self.away], 0)

    def stick(self, x, y):
        self.push = y
        self.pushed += bool(y)

    def pause(self, seconds):
        self.time += seconds
        self.away += self.push * seconds * (-1 if self.slides else 1)


class WayBack(unittest.TestCase):
    def test_he_goes_back_and_stops_there(self):
        for away in (.8, 1.7):
            walker = Walker(away)
            human.walk_back(walker)
            self.assertTrue(abs(walker.away) < stages.AWAY[0] and not walker.push, f"{away} became {walker.away}")

    def test_he_stays_when_he_is_near_or_nobody_says_where_he_is(self):
        for walker in (Walker(.2), Walker(3, blind=True)):
            human.walk_back(walker)
            self.assertEqual(walker.pushed, 0)

    def test_a_way_that_leads_farther_off_ends_soon(self):
        walker = Walker(1, slides=True)
        human.walk_back(walker)
        self.assertTrue(walker.away < 1.6 and not walker.push, walker.away)
        walker = Walker(20)
        human.walk_back(walker, most=2)
        self.assertTrue(walker.time < 4 and not walker.push, "and one that is too long ends too")


class Motion(unittest.TestCase):
    def test_the_same_seed_repeats_every_line_and_another_seed_does_not(self):
        def told(seed):
            bench = Bench()
            person = human.Person(bench.stage, seed)
            person.act(.4, r=person.miss((.2, 1.4, -.6, 0, 0, 0)), fist_r=(1, .9))
            return bench.sent
        self.assertEqual(told(3), told(3))
        self.assertNotEqual(told(3), told(4))

    def test_a_hand_strays_one_to_two_centimetres_and_two_to_four_degrees_and_never_jumps(self):
        for seed in range(12):
            bench = Bench()
            human.Person(bench.stage, seed).act(10)
            track = bench.track("hand r grip")
            off = [[p - q for p, q in zip(pose, human.REST["r"])] for _, pose in track]
            self.assertTrue(.0095 <= max(math.hypot(*o[:3]) for o in off) <= .0205, seed)
            self.assertTrue(1.9 <= max(math.hypot(*o[3:]) for o in off) <= 4.1, seed)
            self.assertLess(max(math.dist(a[1][:3], b[1][:3]) for a, b in zip(track, track[1:])), .004)

    def test_a_head_at_rest_is_never_still(self):
        bench = Bench()
        human.Person(bench.stage, 1).act(3)
        heads = [pose for _, pose in bench.track("head pose")]
        self.assertGreater(max(math.dist(a[:3], b[:3]) for a in heads for b in heads[::20]), .004)

    def test_a_reach_starts_and_ends_slowly_and_arrives(self):
        bench = Bench()
        person = human.Person(bench.stage, 1)
        person.noise = {part: mock.Mock(at=lambda t: (0,) * 6) for part in person.noise}
        person.act(.4, r=(.24, 1.0, -.56, -8, 25, 0))
        z = [pose[2] for _, pose in bench.track("hand r grip")]
        steps = [a - b for a, b in zip(z, z[1:])]
        self.assertAlmostEqual(z[-1], -.56, 3)
        self.assertGreater(max(steps), 4 * max(steps[0], steps[-1]))

    def test_a_fist_closes_the_index_with_the_other_fingers(self):
        bench = Bench()
        human.Person(bench.stage, 1).act(.3, fist_r=(1, .85))
        halfway = [(g[1][0], t[1][0]) for g, t in zip(bench.track("grip r"), bench.track("trigger r")) if .3 < g[1][0] < .9]
        self.assertTrue(halfway and all(trigger > .2 for _, trigger in halfway))
        self.assertEqual((bench.track("grip r")[-1][1], bench.track("trigger r")[-1][1]), ([1], [.85]))

    def test_a_slow_bench_skips_poses_and_the_arm_keeps_its_speed(self):
        bench = Bench(slow=.05)
        person = human.Person(bench.stage, 1)
        person.act(.2, r=(.2, 1.4, -.6, 0, 0, 0))
        self.assertLess(bench.time, .32)
        self.assertGreaterEqual(person.gap, .05)

    def test_walking_goes_on_through_later_acts_and_a_push_is_sent_once(self):
        bench = Bench()
        person = human.Person(bench.stage, 1)
        person.act(.1, walk=(0, .8))
        person.act(.1, r=(.2, 1.3, -.3, 0, 0, 0))
        self.assertEqual([push for _, push in bench.track("stick l")], [[0, .8]])

    def test_swinging_arms_go_opposite_ways(self):
        bench = Bench()
        human.Person(bench.stage, 1).swing_arms(2)
        left, right = ([p[1][2] for p in bench.track(f"hand {side} grip")][30:] for side in "lr")
        self.assertGreater(max(right) - min(right), .35)
        self.assertGreater(max(abs(a - b) for a, b in zip(left, right)), .35)

    def test_a_watch_is_read_with_the_fingers_to_the_right_and_the_back_of_the_hand_at_the_eyes(self):
        hand = (-.05, 1.3, -.32)
        for slant in (-15, 0, 20):
            pose = human.watch(hand, slant=slant)
            q = turned(*pose[3:])
            fingers, back, thumb = rotate(q, (0, -1, 0)), rotate(q, (-1, 0, 0)), rotate(q, (0, 0, -1))
            to_eyes = human.unit([e - h for e, h in zip((0, 1.7, 0), hand)])
            self.assertGreater(sum(a * b for a, b in zip(back, to_eyes)), .999)
            self.assertGreater(fingers[0], .9)
            self.assertGreater(thumb[2], .5, "the thumb is toward the body")

    def test_an_unknown_word_is_refused(self):
        with self.assertRaises(ValueError):
            human.Person(Bench().stage).act(.1, left=(0,) * 6)


if __name__ == "__main__":
    unittest.main()
