EAR = (-0.14, 1.66, 0.07, 0, 70, 0)  # the left grip beside the ear of a head at 1.7 m


def trial(stage):
    """The left hand at its ear with Grip held turns the game's own markings on, each on what it marks, and the player goes on walking. They go when Grip opens and when the hand leaves; at the ear without Grip there are none. Scene slope-2, open-ground or vehicle."""
    status = lambda: stage.ask("vr", "status")

    def seen(count=20):
        """Whether the markings were on, and the frames that showed them, over the next moments."""
        return [(stage.pause(0.15), now := status()) and (now["native_marks"], now["ear_frames"]) for _ in range(count)]

    stage.until("both eyes", lambda: status()["state"] == "eyes", 30)
    stage.hands()
    stage.pause(1)
    before = status()
    stage.expect(not before["native_marks"], "no markings with the hands at rest")
    stage.look("rest")
    stage.hands(left=EAR)
    stage.expect(not any(marks for marks, _ in seen(6)), "no markings at the ear while Grip is open")
    stage.stick(0, 1)
    stage.sim("grip l 1")
    stage.until("the markings to come", lambda: status()["native_marks"], 3)
    stage.pause(0.6)
    pad = stage.ask("pad", "status")
    stage.expect(abs(pad["ly"]) > 10000 and not pad["buttons"] & 15, f"the left stick goes on walking and presses no D-pad: the game reads {pad['ly']} and {pad['buttons'] & 15}")
    stage.expect(not pad["buttons"] & 0x100, "Grip at the ear does not reach the game as its left shoulder button")
    stage.stick(0, 0)
    held = seen()
    stage.note(marks=held, prompts_at_rest=[before["prompt"], before["native_prompts"]])
    stage.expect(all(marks for marks, _ in held), "the markings stay while Grip is held")
    stage.expect(held[-1][1] > held[0][1] > before["ear_frames"], "and they are drawn in the frames that show them")
    stage.look("marks")
    stage.head(yaw=20)  # on a ride the game's own camera does not come along: each marking has to stay on what it marks
    stage.pause(1), stage.look("aside")
    stage.head()
    stage.pause(1)
    stage.sim("grip l 0")
    stage.until("the markings to go when Grip opens", lambda: not status()["native_marks"], 2)
    stage.sim("grip l 1")
    stage.until("the markings to come back", lambda: status()["native_marks"], 3)
    stage.hands()
    stage.until("the markings to go when the hand leaves", lambda: not status()["native_marks"], 2)
    stage.sim("grip l 0")
