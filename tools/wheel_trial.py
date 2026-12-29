"""The wheel of items taken with the pointing hand: where the wheel stands before a head that reads its wrist, and what a closing hand does."""
import math

from grenade_trials import LOOK, WRIST
from stage import Failed

EYES = 0, 1.7, 0
HAND = .22, 1.30, -.28  # the right grip that points
FAR, PIXEL, WHEEL = 1.2, .0007, 720  # core::WristScreen and render::kWheelSize: metres from the head, metres a pixel, pixels across
BELOW = 48  # degrees below the horizon for a head that looks 54 down (core::WristScreen::Follow)
ON_ITEM = .7  # from the middle to the rim


def on_wheel(index, count, out=ON_ITEM):
    """The middle of an item in the simulator's space: the first at the top, the others clockwise. `out` 0 is the middle of the wheel."""
    yaw, down = math.radians(LOOK["yaw"]), math.radians(BELOW)
    ahead = -math.sin(yaw), 0, -math.cos(yaw)
    centre = [e + a * FAR * math.cos(down) - (FAR * math.sin(down) if i == 1 else 0) for i, (e, a) in enumerate(zip(EYES, ahead))]
    right = math.cos(yaw), 0, -math.sin(yaw)
    top = [a * math.sin(down) + (math.cos(down) if i == 1 else 0) for i, a in enumerate(ahead)]
    angle, reach = math.tau * index / count, out * WHEEL * PIXEL / 2
    return [c + reach * (math.sin(angle) * r + math.cos(angle) * t) for c, r, t in zip(centre, right, top)]


class Pointing:
    def __init__(self, stage):
        self.stage, self.rows, self.pushes = stage, [], []
        stage.note(points=self.rows, pushes=self.pushes)  # how many pushes each opening took

    def held(self):
        return (self.stage.ask("gun").get("gun") or {}).get("id")

    def page(self):
        answer = self.stage.ask("gun", "equipment")
        return answer if answer.get("open") and answer.get("models") else None

    def open(self, way=(0, 1)):
        """Looks at the left wrist and pushes the right stick up, or `way`, with the right hand beside it, open and pointing past the wheel. The
        wrist is not read while the game still puts a gun away, so a push that opens nothing is made again, as a person would."""
        stage = self.stage
        stage.hands(left=WRIST, right=(*HAND, -60, 40, 0))
        stage.head(**LOOK)
        for push in range(1, 5):
            stage.pause(.5)
            stage.stick(*way, "r")
            end, page = stage.clock() + .8, None
            while not page and stage.clock() < end:
                stage.pause(.05)
                page = self.page()
            stage.stick(0, 0, "r")
            if page:
                self.pushes.append(push)
                stage.pause(.3)
                return page
        stage.expect(False, "the wheel opens within four pushes of the stick")

    def aim(self, at):
        """Points the right hand there, with the left one still up."""
        stage = self.stage
        x, y, z = (a - h for a, h in zip(at, HAND))
        yaw, pitch = math.degrees(math.atan2(-x, -z)), math.degrees(math.atan2(y, math.hypot(x, z)))
        stage.hands(left=WRIST, right=(*HAND, yaw, pitch + 40, 0))  # an aim pose points 40 degrees below its grip
        stage.pause(.35)

    def close_hand(self, keeps=False):
        stage = self.stage
        stage.sim("grip r .3")
        stage.pause(.03)
        stage.sim("grip r 1")
        stage.pause(.35)
        if keeps:
            return
        stage.sim("grip r 0")
        stage.pause(.3)

    def leave(self, keeps=False):
        if not keeps:
            self.stage.sim("input clear")
        self.stage.stick(0, 0, "r")
        self.stage.head()
        self.stage.hands()
        self.stage.pause(.6)

    def takes(self, name, index, page):
        """The item under the ray comes into the hand. The wheel lets go when a frame takes over a tenth of a second, so a choice that
        brings nothing at all is made once more, and the row says so. Another item than the one under the ray fails at once."""
        stage, wanted = self.stage, page["models"][index]
        row = dict(item=index, wanted=wanted, tries=0, open=[])
        self.rows.append(row)
        while not row.get("held") and row["tries"] < 2:
            page = page or self.open()
            row["tries"] += 1
            self.aim(on_wheel(index, len(page["models"])))
            if row["tries"] == 1:
                stage.picture(f"point_{name}")
                stage.pause(.3)
            row["open"].append(bool(self.page()))  # still there after the picture, right before the hand closes
            self.close_hand()
            self.leave()
            stage.expect(not self.page(), f"{name}: the wheel shuts as the hand closes on an item")
            page, end = None, stage.clock() + 4
            while not row.get("held") and stage.clock() < end:
                stage.pause(.1)
                row["held"] = self.held()
        stage.expect(row["held"] == wanted, f"{name}: the item {index} that the hand pointed at: {row}")

    def tilts(self, index, count):
        """The right stick towards an item, and let go. The hand points past the wheel meanwhile, as `open` left it."""
        turn = math.tau * index / count
        self.stage.stick(round(math.sin(turn), 3), round(math.cos(turn), 3), "r")
        self.stage.pause(.3)
        self.stage.stick(0, 0, "r")
        self.stage.pause(.3)

    def grips(self, index, way=(0, 1), keeps=False):
        """The stick lights an item and the right grip takes it, with no Y. A hand that `keeps` it stays closed."""
        stage, page = self.stage, self.open(way)
        row = dict(item=index, wanted=page["models"][index])
        self.rows.append(row)
        self.tilts(index, len(page["models"]))
        stage.picture(f"lit_item{index}")
        stage.pause(.3)
        self.close_hand(keeps)
        self.leave(keeps)
        end = stage.clock() + 4
        while not row.get("held") and stage.clock() < end:
            stage.pause(.1)
            row["held"] = self.held()
        stage.expect(row["held"] == row["wanted"], f"the closing hand takes the item that the stick lit: {row}")

    def stow(self):
        """Puts the gun away. The game takes no press while it still brings the gun up, so one that does nothing is made again."""
        for last in (False, False, True):
            if not self.held():
                break
            self.stage.pause(1)
            self.stage.press("y", 180)
            try:
                self.stage.until("empty hands", lambda: not self.held(), 3)
            except Failed:
                if last:
                    raise
        self.stage.pause(.6)

    def place(self):
        """Where the body stands on the floor, in metres."""
        stage = self.stage
        return stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1][20:22]

    def blocked(self):
        """The frames in which the watch could not be read, by reason."""
        return self.stage.ask("vr", "status")["wrist_monitor"]["blocked"]

    def walks(self):
        """The left stick walks, and the wheel opens then and stays while he walks on. The row says which action the game was in at each
        look (12 is a slip, 21 lost ground) and which frames could not read the watch, and why."""
        stage = self.stage
        stage.ask("path", "start")
        stage.stick(0, .8)
        try:
            page = self.open()
            self.aim(on_wheel(0, len(page["models"])))
            began, before, seen = self.place(), self.blocked(), []
            for _ in range(20):
                stage.pause(.1)
                seen.append([(stage.ask("arms").get("held") or {}).get("action"), bool(self.page())])
            after = self.blocked()
            row = dict(open=seen[-1][1], metres=round(math.dist(began, self.place()), 2), seen=seen,
                       blocked={why: after[why] - count for why, count in before.items() if after[why] != count})
            stage.note(walks=row)
            stage.picture("walks")
        finally:
            stage.stick(0, 0)
            self.leave()
            stage.ask("path", "stop")
        stage.expect(row["open"] and row["metres"] > .8, f"he walks on with the wheel open: {row}")

    def dismisses(self):
        """A hand that closes on no item shuts the wheel and takes nothing."""
        self.open()
        self.aim(on_wheel(0, 1, 0))
        self.close_hand()
        self.stage.expect(not self.page(), "a hand that closes on the middle of the wheel shuts it")
        self.leave()
        self.stage.expect(not self.held(), f"and takes nothing: {self.held()}")
