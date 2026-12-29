"""The right hand on the lever of the parked truck."""
from math import atan2, degrees, remainder

from body_measure import camera
from truck_measure import Truck


class Lever(Truck):
    def __init__(self, stage):
        super().__init__(stage, "truck_lever")
        self.height = stage.neutral_height()
        stage.head(y=self.height, pitch=-32, z=.18)

    def move(self, x=.27, depth=-.25):
        self.reach(self.height, (x, self.height - .62, depth))

    def close(self):
        self.stage.sim("grip r 0")
        self.move()
        self.stage.pause(.3)
        self.stage.sim("grip r 1")

    def facing(self):
        return degrees(atan2(*camera(self.stage)["frame"][14:16]))

    def held_as_he_does(self):
        """His hand goes on towards the body once it has closed, and after the lever as the view turns. Neither steers."""
        stage = self.stage
        self.close()
        stage.pause(.15)
        self.move(.20)
        self.steering("settled", 0)
        self.move(.08)
        self.steering("after_it_settled", -1)
        self.close()
        stage.pause(1)
        front = self.facing()
        there = self.follow("follows_there", 1, .15, front)
        self.move(.29)
        self.steering("after_the_turn", 1)
        self.move(.15)
        self.steering("straight", 0)
        back = self.follow("follows_back", -1, .27, front)
        stage.note(view_turned_deg=[there, back])
        if there < 20 or abs(back) > 10:
            stage.unknown(f"the view has to turn there and back: {there:.0f} and {back:.0f} degrees")

    def follow(self, name, way, x, front):
        self.stage.sim(f"stick r {way} 0")
        self.stage.pause(.6)
        self.stage.sim("stick r 0 0")
        self.stage.pause(.1)
        self.move(x)
        self.steering(name, 0)
        return remainder(self.facing() - front, 360)
