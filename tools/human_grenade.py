"""Throwing a grenade as the player asked for it: the right grip readies it, the hand aims and the right trigger lets it go."""
import math

from body_measure import camera
from grenade_trials import GrenadeWheel
from human_motion import Person
from human_ride import apart, heading


class Thrower:
    ASIDE = 15  # degrees between the hand and the way the grenade flies

    def __init__(self, stage, seed=8):
        self.stage, self.person, self.wheel, self.rows = stage, Person(stage, seed), GrenadeWheel(stage), []
        self.target = self.wheel.candidate()
        stage.note(throws=self.rows)

    def ready(self):
        self.wheel.equip(self.target)
        self.person.act(.6)

    def throw(self, name, yaw, look, pull=True):
        """The hand points yaw degrees to the left while the head looks elsewhere, and the left hand hangs."""
        stage, person, wheel = self.stage, self.person, self.wheel
        person.act(.4, r=person.miss((.20 - .004 * yaw, 1.42, -.36, yaw, 95, 0)), head=(0, 1.7, 0, look, -3, 0))
        before = wheel.native()
        person.act(.6, fist_r=(1, .08))
        aimed, ahead = wheel.ready(self.target, 4), camera(stage)["frame"][14:16]
        if pull:
            stage.look(f"arc-{len(self.rows)}")
            person.act(.14, fist_r=(1, 1), close=.08)
            person.act(.2, fist_r=(1, .05))
        person.act(.2, fist_r=(0, 0))
        after, end = wheel.native(), stage.clock() + (4 if pull else 1.5)
        while (after["created"] == before["created"] or not pull) and stage.clock() < end:
            person.act(.15)
            after = wheel.native()
        row = dict(throw=name, pull=pull, aimed=aimed, flew=after["created"] - before["created"])
        if row["flew"]:
            way = heading(*after["last"]["velocity"][:2])
            row.update(off_hand=round(apart(heading(*ahead) + yaw, way)), off_look=round(apart(heading(*ahead) + look, way)))
        self.rows.append(row)
        person.act(1.2)

    def verdict(self):
        stage = self.stage
        for row in self.rows:
            stage.expect(row["aimed"], f"{row['throw']}: closing the right hand readies the grenade: {self.rows}")
            stage.expect(row["flew"] == int(row["pull"]), f"{row['throw']}: {int(row['pull'])} grenade leaves, not {row['flew']}")
            stage.expect(not row["pull"] or abs(row["off_hand"]) <= self.ASIDE,
                         f"{row['throw']}: it flies where the hand points, not {row.get('off_hand')} degrees aside ({row.get('off_look')} from the look)")
