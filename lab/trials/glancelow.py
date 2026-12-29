import math

LOOKS = {"ahead": (0, 0), "left": (20, -45), "middle": (0, -45), "right": (-20, -45)}  # yaw and pitch of a head that stays where it is


def trial(stage):
    """A look down past a low left hand, standing and crouched: the drawn shoulders stay under the eyes, with no empty collar in view. Scene slope-2."""
    stage.note(looks=(rows := []))
    stance = lambda: stage.ask("arms", "stance").get("stance")

    def shoulders():
        """The middle of the drawn shoulders from the eyes: ahead and up, in metres."""
        arms = stage.ask("arms")
        joints, now = (arms.get("written") or {}).get("joints"), (arms.get("retarget") or {}).get("current") or {}
        if not joints or not now.get("anchor"):
            return None  # the game's own body is drawn
        eyes, both = now["anchor"]["eyes"], [joints[f"{side}_shoulder"]["model"] for side in ("left", "right")]
        return [round(sum(at[axis] for at in both) / 2 - eyes[axis], 3) for axis in (1, 2)]

    for low in (1, 0):  # it ends on his feet, as the next trial wants him
        if stance() != low:
            stage.stick(0, -1, "r")
            stage.pause(.3)
            stage.stick(0, 0, "r")
            stage.pause(1.5)
        if stance() != low:
            stage.broken(f"the stick did not change the stance to {low}")
        for name, (yaw, pitch) in LOOKS.items():
            stage.hands(left=(-.16, 1.18, -.36, 15, 30, 0))
            stage.head(yaw=yaw, pitch=pitch)
            began, seen = stage.clock(), []
            while stage.clock() - began < 2:
                seen.append(shoulders())
                stage.pause(.1)
            stage.look(f"{name}{low}")
            rows.append({"look": name, "crouched": bool(low), "at": seen[-1], "all": seen})
            stage.head()
            stage.pause(.6)
    lost = [(row["look"], row["crouched"]) for row in rows if None in row["all"][5:]]
    stage.expect(not lost, f"the mod draws the body in every look: {lost}")
    for other, one in zip(rows[:4], rows[4:]):
        stage.expect(math.dist(one["at"], other["at"]) < .08, f"{one['look']}: the shoulders are where a standing player has them: {one['at']}, crouched {other['at']}")
