"""What the setting `sooner_hands` does in the picture: how late a hand is that comes in as an arm does, and whether it goes past the place
where it stops, at 16 reaches without and with it. `handjump` cannot say it: a hand that jumps has no speed."""
import statistics

import hand_delay
import versus
import versus_read

# Move 18 cm in 0.3 s with easing. This simulates a quick reach followed by a stop.
# A burst has 32 pictures, so it begins when the hand is half way: what comes late after the stop has to be in it.
OUT, IN = ("hand r to grip 0.31 1.5 -0.42 0 20 0 250",), ("hand r to grip 0.13 1.5 -0.42 0 20 0 300",)


def reach(one, seconds):
    return versus.legs((0, OUT), (seconds, IN))


def reaches(burst):
    return [seen] if (seen := versus_read.reach(burst)) else []


def trial(stage):
    """With the setting the picture of a reaching hand is at least 8 ms sooner, and goes no farther past its place than without it."""
    def switch(on):
        stage.expect(stage.ask("panel", "set", "sooner_hands", str(int(on))).get("ok") is True, "the setting is taken")
    try:
        later, error, off, on = hand_delay.compare(stage, IN, reach, reaches, at=.7, switch=switch, moves=8)  # 5 minutes, all that the queue gives
    finally:
        switch(False)
    past = [round(statistics.fmean(one["past"] for one in side["all"]), 1) for side in (off, on)]
    stage.note(past=past)
    stage.expect(later + 2 * error <= -8, "the hand is sooner")
    stage.expect(past[1] <= past[0] + 5, "it stops where the hand stops")  # thousandths of the picture's width: some 0.5 cm
