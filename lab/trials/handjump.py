"""How soon the hand in the picture follows the real one, at 20 jumps a build: DS2VR_VERSUS="old=<dll>;new=<dll>" compares two in one opening."""
import hand_delay
import versus
import versus_read

# They are sent without waiting for an answer: that would read the simulator's state file, which holds the headset up just then.
OUT, BACK = ("hand r grip pose 0.30 1.5 -0.42 0 20 0",), ("hand r grip pose 0.05 1.5 -0.42 0 20 0",)


def answers(burst):
    return [seen | {"mean_ms": sum(1 - min(1, max(0, v)) for v in seen["there"]) * 1000 / 90} for seen in versus_read.answer(burst)]


def jump(one, seconds):
    return versus.legs((seconds, BACK if one % 2 else OUT))


def trial(stage):
    """The picture of the right hand follows the hand as soon in the new build as in the old one, or nearly."""
    if two := hand_delay.compare(stage, BACK, jump, answers):
        later, error, *_ = two
        stage.expect(later <= 6 + 2 * error, "the new build's hand is not later than the replay of the pairs says")
