"""Weapon actions of the fake player used by the simulator trials."""
import math

import stage as stages


class WeaponActions:
    def magazine_draws(self):
        count = int(self.magazine_start is not None and self.hands[0][1] - self.magazine_start[1] >= .07)
        return dict(spare_held=count, spare_ready=count, spare_pairs=count, empty_pairs=count)

    def magazine_grip(self, pressure):
        """A fresh squeeze at the hip, then release below the aimed gun. The C++ tests check the trajectory."""
        left, right = self.hands
        start, self.magazine_start = self.magazine_start, None
        if not self.drawn or not left or not right or self.pressed.get(("trigger", "l"), 0) < 0.7:
            return
        if pressure >= 0.7 and left[0] < -0.1 and left[1] < 1.2:
            self.magazine_start = left
        if pressure < 0.35 and start and left[1] - start[1] > 0.22 and 0.09 < right[1] - left[1] < 0.24:
            if math.hypot(right[0] - left[0], right[2] - left[2]) < 0.15:
                self.tap_b(90)

    def dpad_right(self):
        """The game's D-pad right, which draws the weapon or puts it away, unless this game cannot."""
        if self.draws and self.cycles and self.pressed.get(("grip", "l"), 0) >= 0.6:
            self.chosen = 13 if self.chosen == 12 else 12
            self.drawn = True
        elif self.drawn and self.holsters:
            self.drawn = False
            if not self.remembers:
                self.chosen = 12
        elif not self.drawn and self.draws:
            self.drawn = True

    @staticmethod
    def apart(a, b):
        """The angle in degrees between two directions given as degrees to the left and up."""
        way = lambda left, up: (-math.sin(math.radians(left)) * math.cos(math.radians(up)),
                                math.cos(math.radians(left)) * math.cos(math.radians(up)), math.sin(math.radians(up)))
        return math.degrees(math.acos(max(-1, min(1, sum(p * q for p, q in zip(way(*a), way(*b)))))))

    def holds_gun(self):
        """Whether the left hand holds the drawn gun: its grip closed within 20 cm of the right hand, unless this mod keeps it apart."""
        left, right = self.hands[0], self.hands[1]
        return bool(self.drawn and not self.off_gun and left and right and self.pressed.get(("grip", "l"), 0) >= 0.7
                    and (self.grabby or math.dist(left[:3], (right[0] - 0.05, *right[1:3])) <= 0.2))

    def aiming(self):
        return self.drawn and (self.pressed.get(("trigger", "l"), 0) >= 0.5 or (not self.unaimed and self.holds_gun()))

    def fire(self, pull):
        """Fire on a pull. The barrel is 2 degrees left and 7 down at pitch 90. The reticle follows the head."""
        was, self.pulled = self.pulled, pull >= 0.5
        if self.jammed or not (self.pulled and not was and self.aiming()):
            return
        yaw, pitch = self.hands[1][3:5] if self.hands[1] else (0, 90)
        reticle = (self.turned[0], self.turned[1])
        barrel = (yaw + 2 + 180 * self.backwards, pitch - 97) if self.follows else reticle
        self.shots += 1
        self.last = {"start": {"x": 0.0, "y": 0.0, "z": 1.4}, "speed": 600.0, "shot": dict(zip(("left", "up"), barrel)),
                     "reticle": dict(zip(("left", "up"), reticle)), "apart": self.apart(barrel, reticle)}
        self.kicking -= 1
        for hand, kick in enumerate(self.kick if self.kicking >= 0 else ()):
            felt = min(1, kick * self.panel.fit["vibration_percent"] / 100)  # the personal fit scales every pulse
            self.peaks[hand], self.applied[hand] = max(self.peaks[hand], felt), self.applied[hand] + bool(kick)

    def weapon(self, out):
        """The D-pad draws or stows. The stage reports a gun left out as broken."""
        if self.drawn != out and (self.holsters if self.drawn else self.draws):
            self.drawn = out
        if not out and self.drawn:
            raise stages.Broken("the weapon stayed out, or the game is not as it was")
        return self.drawn == out
